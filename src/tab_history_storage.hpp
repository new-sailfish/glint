#pragma once

#include "glint/core.hpp"

#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>

namespace glint {

class TabHistoryStorage {
public:
    explicit TabHistoryStorage(std::filesystem::path dbfile);
    struct Hooks {
        std::function<std::chrono::steady_clock::time_point()> now = std::chrono::steady_clock::now;
        std::function<void()> before_write;
    };
    TabHistoryStorage(std::filesystem::path dbfile, Hooks hooks);
    void wake();
    struct Stats { std::uint64_t failed_batches, retried_batches, overflow_events; };
    Stats stats() const;
    ~TabHistoryStorage();
    TabHistoryStorage(const TabHistoryStorage&) = delete;
    TabHistoryStorage& operator=(const TabHistoryStorage&) = delete;

    void record(Tab tab);
    std::vector<Tab> hot(std::wstring_view query) const;
    void search(std::wstring query, std::function<void(std::vector<Tab>)> callback);

private:
    struct Impl;
    std::shared_ptr<Impl> impl_;
};

} // namespace glint
