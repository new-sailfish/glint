#include "upgrade_guide.hpp"
#include "glint/core.hpp"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <algorithm>
#include <fstream>
#include <limits>

namespace glint {
std::span<const UpgradeGuideEntry> unread_guides(int completed, std::span<const UpgradeGuideEntry> entries) {
    return {std::find_if(entries.begin(), entries.end(), [completed](const auto& entry) { return entry.version > completed; }), entries.end()};
}
bool UpgradeGuideState::needed(bool registered_or_old) const {
    return completed < kLatestUpgradeGuideVersion || (registered_or_old && is_extension_outdated(acked));
}
namespace {
bool save(const std::filesystem::path& path, const UpgradeGuideState& state) {
    if (!path.is_absolute()) return false;
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) return false;
    const auto bytes = Json(Json::Object{{"schemaVersion", 1}, {"completedGuideVersion", state.completed},
        {"ackedExtensionVersion", wide_to_utf8(state.acked)}, {"lastSeenAppVersion", state.last_seen}}).dump();
    wchar_t temp[MAX_PATH]{};
    if (!GetTempFileNameW(path.parent_path().c_str(), L"glu", 0, temp)) return false;
    std::ofstream output(std::filesystem::path(temp), std::ios::binary | std::ios::trunc);
    output << bytes;
    output.close();
    if (output && MoveFileExW(temp, path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    DeleteFileW(temp);
    return false;
}
}
bool UpgradeGuideState::acknowledge(const std::filesystem::path& path, std::string_view app_version) {
    UpgradeGuideState next{std::max(completed, kLatestUpgradeGuideVersion), is_extension_outdated(acked) ? kBundledExtensionVersion : acked, std::string(app_version)};
    if (!save(path, next)) return false;
    *this = std::move(next);
    return true;
}
UpgradeGuideState load_guides(const std::filesystem::path& path, bool registered_or_old, std::string_view app_version) {
    UpgradeGuideState state;
    std::error_code error;
    if (!std::filesystem::exists(path, error) && !error && !registered_or_old) {
        state.acknowledge(path, app_version);
        return state;
    }
    try {
        if (std::filesystem::file_size(path, error) > 65536 || error) return state;
        std::ifstream input(path, std::ios::binary);
        const auto json = Json::parse(std::string(std::istreambuf_iterator<char>(input), {}));
        const auto completed = json.at("completedGuideVersion").as_integer();
        if (json.at("schemaVersion").as_integer() != 1 || completed < 0 || completed > std::numeric_limits<int>::max()) return state;
        state = {static_cast<int>(completed), utf8_to_wide(json.at("ackedExtensionVersion").as_string()), json.at("lastSeenAppVersion").as_string()};
        if (state.last_seen != app_version) { state.last_seen = app_version; save(path, state); }
    } catch (const ProtocolError&) {}
    return state;
}
}
