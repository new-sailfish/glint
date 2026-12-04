#include "tab_history_storage.hpp"
#include "sqlite3.h"
#include <atomic>
#include <future>
#include <iostream>
#include <random>

using namespace glint;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
Tab entry(int id, std::wstring title = L"Article") {
    Tab tab;
    tab.key.source = TabSource::History;
    tab.url = L"https:" L"//example.test/" + std::to_wstring(id);
    tab.title = std::move(title); tab.browser = L"Chrome";
    tab.closed_at = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    return tab;
}
std::vector<Tab> search(TabHistoryStorage& store, std::wstring query) {
    auto promise = std::make_shared<std::promise<std::vector<Tab>>>();
    auto result = promise->get_future();
    store.search(std::move(query), [promise](auto rows){ promise->set_value(std::move(rows)); });
    require(result.wait_for(5s) == std::future_status::ready, "worker stalled");
    return result.get();
}
void exercise(const std::filesystem::path& path) {
    std::atomic<int> seconds = 0, writes = 0;
    TabHistoryStorage::Hooks hooks;
    hooks.now = [&]{ return Clock::time_point{} + std::chrono::seconds(seconds.load()); };
    hooks.before_write = [&]{ ++writes; };
    {
        TabHistoryStorage store(path, hooks);
        auto tab = entry(1, L"Old title");
        store.record(tab);
        seconds = 29; store.wake();
        for (int index = 1; index < 20; ++index) store.record(tab);
        require(search(store, L"").empty() && writes == 0, "20 events at 29s stay in RAM");
        require(store.hot(L"OLD").at(0).close_count == 20, "immediate hot count");
        seconds = 30; store.wake();
        require(search(store, L"old").at(0).close_count == 20, "first event starts deadline");
        tab.title = L"Updated article 搜索历史记录"; tab.url += L"#new";
        for (int index = 0; index < 21; ++index) store.record(tab);
        auto rows = search(store, L"\"pdat\" art");
        require(rows.size() == 1 && rows[0].close_count == 41 && rows[0].url == tab.url &&
            rows[0].key.target_id == history_url_key(tab.url), "FTS and canonical upsert");
        require(search(store, L"Old").empty(), "old title removed from FTS");
        require(search(store, L"历史").size() == 1 && search(store, L"索历史").size() == 1, "partial CJK");
        for (int index = 2; index <= 51; ++index) store.record(entry(index));
        store.record(entry(2)); store.record(entry(52));
        auto recent = store.hot(L"");
        require(recent.size() == 50 && recent[1].url == entry(2).url, "refresh updates LRU order");
        require(store.hot(L"Updated").empty(), "evicted entry is not hot");
    }
    TabHistoryStorage reopened(path);
    require(search(reopened, L"Updated").at(0).close_count == 41, "evicted record persists");
    require(search(reopened, L"52").size() == 1, "shutdown flushes tail");
    require(reopened.hot(L"").size() == 50, "startup warms only 50 entries");
}
void mixed_case_schemes(const std::filesystem::path& path) {
    const std::wstring urls[] = {L"HTTP://example.test/FullPath?Query=1#fragment", L"hTtPs://example.test/Case#Anchor"};
    {
        TabHistoryStorage store(path);
        for (const auto& url : urls) {
            auto tab = entry(1);
            tab.url = url;
            store.record(tab);
            auto hot = store.hot(url);
            require(hot.size() == 1 && hot.front().url == url, "hot cache preserves full mixed-case URL");
        }
    }
    TabHistoryStorage reopened(path);
    for (const auto& url : urls) {
        auto rows = search(reopened, url);
        require(rows.size() == 1 && rows.front().url == url, "persisted history preserves full mixed-case URL");
    }
}
void blocked(const std::filesystem::path& file) {
    auto gate = std::make_shared<std::promise<void>>();
    auto entered = std::make_shared<std::promise<void>>();
    auto ready = entered->get_future();
    TabHistoryStorage::Hooks hooks;
    hooks.before_write = [entered, wait = gate->get_future().share()]() mutable {
        if (entered) { entered->set_value(); entered.reset(); wait.wait_for(5s); }
    };
    auto store = std::make_unique<TabHistoryStorage>(file, hooks);
    for (int index = 0; index < 21; ++index) store->record(entry(1));
    require(ready.wait_for(5s) == std::future_status::ready, "21 events trigger write");
    auto start = Clock::now();
    for (int index = 0; index < 1026; ++index) store->record(entry(2));
    require(store->stats().overflow_events == 2 && store->hot(L"").size() == 2, "bounded queue during blocked write");
    require(Clock::now() - start < 1s, "producer should not wait for disk");
    auto done = std::make_shared<std::promise<void>>(); auto result = done->get_future();
    store->search(L"", [done](auto){ done->set_value(); });
    start = Clock::now(); store.reset();
    require(Clock::now() - start < 1s, "destructor has a strict deadline");
    gate->set_value();
    require(result.wait_for(5s) == std::future_status::ready, "detached state safely finishes callback");
}
void retry_and_prune(const std::filesystem::path& path) {
    std::atomic<int> seconds = 0, attempts = 0;
    TabHistoryStorage::Hooks hooks;
    hooks.now = [&]{ return Clock::time_point{} + std::chrono::seconds(seconds.load()); };
    hooks.before_write = [&]{ if (++attempts == 1) throw std::runtime_error("simulated disk failure"); };
    {
        TabHistoryStorage store(path, hooks);
        for (int index = 0; index < 21; ++index) store.record(entry(1));
        require(search(store, L"").empty() && store.stats().failed_batches == 1, "failed batch stays pending");
        store.record(entry(2)); seconds = 2; store.wake();
        require(search(store, L"").at(0).close_count == 21 && store.stats().retried_batches == 1,
            "retry preserves all close events");
    }
    sqlite3* raw = nullptr;
    auto name = path.u8string();
    require(sqlite3_open(reinterpret_cast<const char*>(name.c_str()), &raw) == SQLITE_OK, "open fixture");
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(raw, sqlite3_close);
    const char* seed = R"sql(BEGIN;
INSERT INTO history VALUES('expired','expired','expired','','',1,10);
WITH RECURSIVE series(number) AS (VALUES(1) UNION ALL SELECT number+1 FROM series WHERE number<10001)
INSERT INTO history SELECT printf('key%d',number),printf('item%d',number),'SearchRank','','',
 (unixepoch()+1)*1000+number,CASE WHEN number=2 THEN 999 ELSE 1 END FROM series; COMMIT;)sql";
    require(sqlite3_exec(raw,seed,nullptr,nullptr,nullptr) == SQLITE_OK, "seed retention fixture");
    db.reset();
    TabHistoryStorage reopened(path);
    auto rows = search(reopened, L"SearchRank");
    require(rows.size() == 100 && rows.front().close_count == 999, "rank by frequency before limit");
    require(search(reopened, L"expired").empty(), "TTL removes stale data");
    require(sqlite3_open(reinterpret_cast<const char*>(name.c_str()), &raw) == SQLITE_OK, "inspect retention");
    db.reset(raw);
    sqlite3_stmt* count = nullptr;
    require(sqlite3_prepare_v2(raw,"SELECT count(*),min(closed) FROM history",-1,&count,nullptr) == SQLITE_OK, "count records");
    std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> stmt(count, sqlite3_finalize);
    require(sqlite3_step(count) == SQLITE_ROW && sqlite3_column_int(count,0) == 10000 &&
        sqlite3_column_int64(count,1) > 1, "retention physically deletes old rows");
}
int main() {
    const auto root = std::filesystem::temp_directory_path() /
        ("glint-storage-" + std::to_string(std::random_device{}()));
    try { exercise(root / "history.db"); mixed_case_schemes(root / "scheme.db"); blocked(root / "blocked.db"); retry_and_prune(root / "retry.db"); }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
    std::error_code ignored;
    std::filesystem::remove(root / "history.db", ignored);
    std::filesystem::remove(root / "scheme.db", ignored);
    std::filesystem::remove(root / "blocked.db", ignored);
    std::filesystem::remove(root / "retry.db", ignored);
    std::filesystem::remove(root, ignored);
    return 0;
}

