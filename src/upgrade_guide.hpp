#pragma once
#include <filesystem>
#include <span>
#include <string>

namespace glint {
struct UpgradeGuideEntry {
    int version;
    const char* id;
    const wchar_t *title_en, *title_zh, *body_en, *body_zh;
    bool requires_extension_reload;
};
inline constexpr UpgradeGuideEntry kUpgradeGuides[] = {
    {1, "closed-tab-history-0.1.7", L"Restore closed pages", L"恢复已关闭网页",
     L"Glint remembers closed pages so you can reopen them from search. Reload the Glint extension once in each connected browser profile to use version 0.1.7.",
     L"Glint 现在可以记住已关闭网页，并在搜索中恢复打开。请在每个已连接的浏览器配置文件中重新加载一次 Glint 扩展，启用 0.1.7。", true}
};
inline constexpr int kLatestUpgradeGuideVersion = std::end(kUpgradeGuides)[-1].version;
std::span<const UpgradeGuideEntry> unread_guides(int completed, std::span<const UpgradeGuideEntry> entries = kUpgradeGuides);
struct UpgradeGuideState {
    int completed = 0;
    std::wstring acked;
    std::string last_seen;
    bool needed(bool registered_or_old) const;
    bool acknowledge(const std::filesystem::path& path, std::string_view app_version);
};
UpgradeGuideState load_guides(const std::filesystem::path& path, bool registered_or_old, std::string_view app_version);
}
