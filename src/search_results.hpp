#pragma once

#include "glint/core.hpp"
#include "search_navigation.hpp"

#include <optional>
#include <algorithm>
#include <mutex>
#include <unordered_set>

namespace glint {

class HistorySearchMailbox {
public:
    std::uint64_t begin(HWND window) {
        std::lock_guard lock(mutex_);
        window_ = window;
        rows_.reset();
        return ++generation_;
    }

    void publish(std::uint64_t generation, std::vector<Tab> rows, UINT message) {
        std::lock_guard lock(mutex_);
        if (!window_ || generation != generation_) return;
        rows_ = std::move(rows);
        PostMessageW(window_, message, 0, 0);
    }

    std::optional<std::vector<Tab>> take() {
        std::lock_guard lock(mutex_);
        return std::exchange(rows_, std::nullopt);
    }

private:
    std::mutex mutex_;
    HWND window_ = nullptr;
    std::uint64_t generation_ = 0;
    std::optional<std::vector<Tab>> rows_;
};

inline void append_history_results(std::vector<Tab>& rows, const std::unordered_set<std::wstring>& open_urls,
                                   const std::vector<Tab>& hot, const std::vector<Tab>& disk) {
    std::unordered_set<std::wstring> seen;
    auto append = [&](const Tab& tab) {
        const auto& key = tab.key.target_id;
        if (!key.empty() && !open_urls.contains(key) && seen.insert(key).second) rows.push_back(tab);
    };
    const auto first = rows.size();
    for (const auto& tab : hot) append(tab);
    for (const auto& tab : disk) append(tab);
    std::sort(rows.begin() + first, rows.end(), [](const Tab& left, const Tab& right) {
        if (left.close_count != right.close_count) return left.close_count > right.close_count;
        if (left.closed_at != right.closed_at) return left.closed_at > right.closed_at;
        return left.key.target_id < right.key.target_id;
    });
}

class SearchResultSelection {
public:
    // Capture identity before replacing rows; positions can change on updates.
    void prepare(HWND list, std::wstring_view query, const std::vector<Tab>& rows, bool reset = false) {
        selected_key_.reset();
        if (!reset && query == query_) {
            const int selected = ListView_GetNextItem(list, -1, LVNI_SELECTED);
            if (selected >= 0 && static_cast<std::size_t>(selected) < rows.size())
                selected_key_ = rows[static_cast<std::size_t>(selected)].key;
        }
        query_ = query;
    }

    void restore(HWND edit, HWND list, const std::vector<Tab>& rows) const {
        ListView_SetItemState(list, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
        if (rows.empty()) {
            if (GetFocus() == list) focus_search_edit(edit);
            return;
        }
        int selected = 0;
        if (selected_key_) {
            for (std::size_t i = 0; i < rows.size(); ++i) {
                if (rows[i].key == *selected_key_) {
                    selected = static_cast<int>(i);
                    break;
                }
            }
        }
        // Selection/focused-row state is separate from keyboard focus. Leave
        // the EDIT and its caret alone while highlighting the initial result.
        ListView_SetItemState(list, selected, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EnsureVisible(list, selected, FALSE);
    }

private:
    std::wstring query_;
    std::optional<TabKey> selected_key_;
};

} // namespace glint
