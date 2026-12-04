#include "upgrade_guide.hpp"
#include "glint/core.hpp"
#include <windows.h>
#include <cassert>
#include <fstream>

int main() {
    using namespace glint;
    for (auto version : {L"", L"0.1.6", L"0.1", L"0.01.8", L"1.0.-1", L"1.0.0.0", L"1.2.3x"}) assert(is_extension_outdated(version));
    for (auto version : {L"0.1.7", L"0.1.10", L"1.0.0"}) assert(!is_extension_outdated(version));
    UpgradeGuideEntry entries[]{kUpgradeGuides[0], kUpgradeGuides[0]}; entries[1].version = 2;
    assert(unread_guides(0, entries).size() == 2 && unread_guides(1, entries).front().version == 2);
    const auto root = std::filesystem::temp_directory_path() / (L"glint-guides-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    const auto path = root / L"cache" / L"upgrade-guides.json";
    assert(load_guides(path, true, "1").needed(true) && !std::filesystem::exists(path));
    assert(!load_guides(path, false, "1").needed(true));
    auto state = load_guides(path, true, "2");
    assert(state.completed == kLatestUpgradeGuideVersion && state.acked == kBundledExtensionVersion && state.last_seen == "2");
    std::ofstream(path) << "{oops";
    assert(load_guides(path, false, "2").needed(false));
    state.acked = L"0.1.6";
    assert(!state.needed(false) && state.needed(true));
    assert(state.acknowledge(path, "3"));
    assert(!load_guides(path, true, "3").needed(true));
    std::filesystem::remove_all(root);
}
