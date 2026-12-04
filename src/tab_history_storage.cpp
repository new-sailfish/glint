#include "tab_history_storage.hpp"
#include "sqlite3.h"

#include <algorithm>
#include <condition_variable>
#include <cwctype>
#include <deque>
#include <list>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>

namespace glint {
namespace {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using Batch = std::deque<Tab>;
using Callback = std::function<void(std::vector<Tab>)>;
using Database = std::unique_ptr<sqlite3, decltype(&sqlite3_close)>;

std::int64_t cutoff() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch() - 24h * 30).count();
}
void check(int status, sqlite3* db) {
    if (status != SQLITE_OK) throw std::runtime_error(sqlite3_errmsg(db));
}
void execute(sqlite3* db, const char* sql) { check(sqlite3_exec(db, sql, nullptr, nullptr, nullptr), db); }
struct Statement {
    sqlite3* db;
    sqlite3_stmt* stmt = nullptr;
    Statement(sqlite3* handle, const char* sql) : db(handle) {
        check(sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr), db);
    }
    ~Statement() { sqlite3_finalize(stmt); }
    void bind(int index, std::wstring_view value) {
        auto bytes = wide_to_utf8(value);
        check(sqlite3_bind_text64(stmt, index, bytes.data(), bytes.size(), SQLITE_TRANSIENT, SQLITE_UTF8), db);
    }
    void bind(int index, std::int64_t value) { check(sqlite3_bind_int64(stmt, index, value), db); }
    std::wstring field(int index) const {
        auto bytes = reinterpret_cast<const char*>(sqlite3_column_text(stmt, index));
        return bytes ? utf8_to_wide({bytes, static_cast<std::size_t>(sqlite3_column_bytes(stmt, index))}) : L"";
    }
    bool row() {
        int status = sqlite3_step(stmt);
        if (status == SQLITE_ROW) return true;
        if (status != SQLITE_DONE) check(status, db);
        return false;
    }
};
Database connect(const std::filesystem::path& file) {
    if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path());
    sqlite3* raw = nullptr;
    auto name = file.u8string();
    auto status = sqlite3_open_v2(reinterpret_cast<const char*>(name.c_str()), &raw,
        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX, nullptr);
    Database db(raw, sqlite3_close);
    check(status, raw);
    sqlite3_busy_timeout(raw, 150);
    execute(raw, R"sql(PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL; BEGIN;
CREATE TABLE IF NOT EXISTS history(key TEXT NOT NULL UNIQUE, url TEXT NOT NULL, title TEXT NOT NULL,
 browser TEXT NOT NULL, profile TEXT NOT NULL, closed INTEGER NOT NULL, visits INTEGER NOT NULL);
CREATE INDEX IF NOT EXISTS recent ON history(closed DESC);
CREATE VIRTUAL TABLE IF NOT EXISTS history_fts USING fts5(title,url,content='history',content_rowid='rowid',tokenize='trigram');
CREATE TRIGGER IF NOT EXISTS history_insert AFTER INSERT ON history BEGIN
 INSERT INTO history_fts(rowid,title,url) VALUES(new.rowid,new.title,new.url); END;
CREATE TRIGGER IF NOT EXISTS history_delete AFTER DELETE ON history BEGIN
 INSERT INTO history_fts(history_fts,rowid,title,url) VALUES('delete',old.rowid,old.title,old.url); END;
CREATE TRIGGER IF NOT EXISTS history_update AFTER UPDATE OF title,url ON history BEGIN
 INSERT INTO history_fts(history_fts,rowid,title,url) VALUES('delete',old.rowid,old.title,old.url);
 INSERT INTO history_fts(rowid,title,url) VALUES(new.rowid,new.title,new.url); END; COMMIT;)sql");
    return db;
}
void prune(sqlite3* db) {
    Statement expired(db, "DELETE FROM history WHERE closed < ?");
    expired.bind(1, cutoff()); expired.row();
    execute(db, "DELETE FROM history WHERE rowid IN (SELECT rowid FROM history ORDER BY closed DESC,rowid DESC LIMIT -1 OFFSET 10000)");
}
void commit(sqlite3* db, const Batch& batch) {
    execute(db, "BEGIN IMMEDIATE");
    try {
        Statement upsert(db, R"sql(INSERT INTO history(key,url,title,browser,profile,closed,visits) VALUES(?,?,?,?,?,?,1)
ON CONFLICT(key) DO UPDATE SET visits=visits+1,closed=max(closed,excluded.closed),
 url=CASE WHEN excluded.closed>=closed THEN excluded.url ELSE url END,
 title=CASE WHEN excluded.closed>=closed THEN excluded.title ELSE title END,
 browser=CASE WHEN excluded.closed>=closed THEN excluded.browser ELSE browser END,
 profile=CASE WHEN excluded.closed>=closed THEN excluded.profile ELSE profile END)sql");
        for (const auto& tab : batch) {
            upsert.bind(1, tab.key.target_id); upsert.bind(2, tab.url); upsert.bind(3, tab.title);
            upsert.bind(4, tab.browser); upsert.bind(5, tab.profile_label); upsert.bind(6, tab.closed_at);
            upsert.row(); check(sqlite3_reset(upsert.stmt), db);
        }
        prune(db); execute(db, "COMMIT");
    } catch (...) {
        sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr);
        throw;
    }
}
std::vector<std::wstring> terms(std::wstring_view query) {
    std::vector<std::wstring> result;
    std::wstring token;
    for (wchar_t value : query.substr(0, 512)) {
        if (value >= 128 || std::iswalnum(value)) token += static_cast<wchar_t>(std::towlower(value));
        else if (!token.empty()) { result.push_back(std::move(token)); token.clear(); }
    }
    if (!token.empty()) result.push_back(std::move(token));
    return result;
}
std::vector<Tab> lookup(sqlite3* db, std::wstring_view query, int limit) {
    std::wstring match;
    std::vector<std::wstring> short_tokens;
    for (const auto& token : terms(query)) {
        if (std::count_if(token.begin(), token.end(), [](wchar_t unit){return unit < 0xdc00 || unit > 0xdfff;}) < 3) {
            short_tokens.push_back(token); continue;
        }
        if (!match.empty()) match += L" AND ";
        match += L"\"" + token + L"\"";
    }
    if (match.empty() && short_tokens.empty() && !query.empty()) return {};
    std::string sql = "SELECT key,h.title,h.url,browser,profile,closed,visits FROM history h ";
    if (!match.empty()) sql += "JOIN history_fts ON h.rowid=history_fts.rowid ";
    sql += "WHERE closed>=?1 ";
    if (!match.empty()) sql += "AND history_fts MATCH ?3 ";
    int index = 4;
    for (const auto& token : short_tokens) {
        auto parameter = std::to_string(index++);
        sql += "AND (instr(lower(h.title),?" + parameter + ") OR instr(lower(h.url),?" + parameter + ")) ";
    }
    sql += query.empty() ? "ORDER BY closed DESC,h.rowid DESC LIMIT ?2" :
        "ORDER BY visits DESC,closed DESC,h.rowid DESC LIMIT ?2";
    Statement rows(db, sql.c_str());
    rows.bind(1, cutoff()); rows.bind(2, limit);
    if (!match.empty()) rows.bind(3, match);
    index = 4;
    for (const auto& token : short_tokens) rows.bind(index++, token);
    std::vector<Tab> result;
    while (rows.row()) {
        Tab tab;
        tab.key = {0, 0, TabSource::History, rows.field(0)};
        tab.title = rows.field(1); tab.url = rows.field(2); tab.browser = rows.field(3);
        tab.profile_label = rows.field(4); tab.closed_at = sqlite3_column_int64(rows.stmt, 5);
        tab.close_count = sqlite3_column_int64(rows.stmt, 6);
        result.push_back(std::move(tab));
    }
    return result;
}
} // namespace

struct TabHistoryStorage::Impl {
    std::filesystem::path file;
    Hooks hooks;
    mutable std::mutex mutex;
    std::condition_variable cv;
    std::list<Tab> recent;
    std::unordered_map<std::wstring, std::list<Tab>::iterator> index;
    Batch pending;
    Clock::time_point first{};
    std::optional<std::pair<std::wstring, Callback>> request;
    bool stopping = false;
    bool done = false;
    Stats counters{};
    std::thread worker;

    Impl(std::filesystem::path path, Hooks timers) : file(std::move(path)), hooks(std::move(timers)) {}
    void trim() {
        if (recent.size() <= 50) return;
        index.erase(recent.back().key.target_id); recent.pop_back();
    }
    void warm(std::vector<Tab> rows) {
        std::lock_guard lock(mutex);
        for (auto& row : rows) {
            auto found = index.find(row.key.target_id);
            if (found != index.end()) { found->second->close_count += row.close_count; continue; }
            if (recent.size() == 50) continue;
            recent.push_back(std::move(row));
            index[recent.back().key.target_id] = std::prev(recent.end());
        }
    }
    void record(Tab tab) {
        auto scheme = tab.url.substr(0, 8);
        for (auto& unit : scheme) if (unit >= L'A' && unit <= L'Z') unit += L'a' - L'A';
        if (tab.key.source != TabSource::History || tab.closed_at < cutoff() ||
            !(scheme.starts_with(L"http://") || scheme.starts_with(L"https://"))) return;
        tab.key = {0, 0, TabSource::History, history_url_key(tab.url)};
        tab.close_count = 1;
        std::lock_guard lock(mutex);
        if (pending.empty()) first = hooks.now();
        if (pending.size() >= 1024) { pending.pop_front(); ++counters.overflow_events; }
        pending.push_back(tab);
        auto found = index.find(tab.key.target_id);
        if (found != index.end()) {
            auto& prior = *found->second;
            auto count = prior.close_count + 1;
            if (tab.closed_at >= prior.closed_at) prior = std::move(tab);
            prior.close_count = count;
            recent.splice(recent.begin(), recent, found->second);
        } else {
            recent.push_front(std::move(tab)); index[recent.front().key.target_id] = recent.begin(); trim();
        }
        cv.notify_one();
    }
    void run() {
        Database db(nullptr, sqlite3_close);
        Batch retry;
        Clock::time_point backoff = Clock::time_point::min();
        auto maintenance = hooks.now();
        unsigned shutdown_attempts = 0;
        for (;;) {
            Batch batch;
            decltype(request) task;
            bool finish = false, maintain = false;
            {
                std::unique_lock lock(mutex);
                const auto now = hooks.now();
                finish = stopping;
                if (finish || now >= backoff) {
                    if (!retry.empty()) { batch.swap(retry); ++counters.retried_batches; }
                    if (finish && !batch.empty()) {
                        for (auto& tab : pending) batch.push_back(std::move(tab));
                        pending.clear();
                    }
                    if (batch.empty() && (finish || pending.size() > 20 || now >= first + 30s)) batch.swap(pending);
                    maintain = now >= maintenance;
                }
                task.swap(request);
                if (!finish && batch.empty() && !maintain && !task) {
                    auto next = maintenance;
                    if (!pending.empty()) next = std::min(next, first + 30s);
                    if (!retry.empty()) next = backoff;
                    cv.wait_for(lock, std::max(next, backoff) - now);
                    continue;
                }
            }
            std::vector<Tab> results;
            try {
                if (!db && (finish || hooks.now() >= backoff)) {
                    db = connect(file); prune(db.get()); warm(lookup(db.get(), L"", 50));
                }
                if (!batch.empty()) {
                    if (hooks.before_write) hooks.before_write();
                    commit(db.get(), batch); batch.clear();
                } else if (maintain && db) prune(db.get());
                if (task && db) results = lookup(db.get(), task->first, 100);
                if (maintain) maintenance = hooks.now() + 1h;
            } catch (...) {
                if (!batch.empty()) { std::lock_guard lock(mutex); ++counters.failed_batches; retry.swap(batch); }
                backoff = hooks.now() + 2s;
            }
            if (task && task->second) { try { task->second(std::move(results)); } catch (...) {} }
            if (finish) {
                std::lock_guard lock(mutex);
                if ((pending.empty() && retry.empty()) || ++shutdown_attempts >= 3) return;
            }
        }
    }
};

TabHistoryStorage::TabHistoryStorage(std::filesystem::path path) : TabHistoryStorage(std::move(path), Hooks{}) {}
TabHistoryStorage::TabHistoryStorage(std::filesystem::path path, Hooks hooks)
    : impl_(std::make_shared<Impl>(std::move(path), std::move(hooks))) {
    impl_->worker = std::thread([state = impl_] {
        state->run();
        std::lock_guard lock(state->mutex); state->done = true; state->cv.notify_all();
    });
}
TabHistoryStorage::~TabHistoryStorage() {
    std::unique_lock lock(impl_->mutex);
    impl_->stopping = true; impl_->cv.notify_all();
    if (impl_->worker.get_id() != std::this_thread::get_id() &&
        impl_->cv.wait_for(lock, 300ms, [&]{ return impl_->done; })) impl_->worker.join();
    else impl_->worker.detach();
}
TabHistoryStorage::Stats TabHistoryStorage::stats() const {
    std::lock_guard lock(impl_->mutex); return impl_->counters;
}
void TabHistoryStorage::record(Tab tab) { impl_->record(std::move(tab)); }
void TabHistoryStorage::wake() { std::lock_guard lock(impl_->mutex); impl_->cv.notify_one(); }
std::vector<Tab> TabHistoryStorage::hot(std::wstring_view query) const {
    std::vector<Tab> result;
    auto tokens = terms(query);
    if (tokens.empty() && !query.empty()) return result;
    auto oldest = cutoff();
    std::lock_guard lock(impl_->mutex);
    for (const auto& tab : impl_->recent) {
        if (tab.closed_at < oldest) continue;
        if (!tokens.empty()) {
            auto text = tab.title + L" " + tab.url;
            std::transform(text.begin(), text.end(), text.begin(), [](wchar_t value){return static_cast<wchar_t>(std::towlower(value));});
            if (!std::all_of(tokens.begin(), tokens.end(), [&](const auto& token){return text.find(token) != text.npos;})) continue;
        }
        result.push_back(tab);
    }
    return result;
}
void TabHistoryStorage::search(std::wstring query, Callback callback) {
    std::lock_guard lock(impl_->mutex);
    impl_->request.emplace(std::move(query), std::move(callback)); impl_->cv.notify_one();
}
} // namespace glint
