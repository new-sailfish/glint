#pragma once
#include "browser_launch.hpp"
#include "connection_overview.hpp"
#include "upgrade_guide.hpp"
#include <functional>
#include <array>
#include <windows.h>

namespace glint {
class UpgradeGuideWindow {
public:
    using Browser = browser_launch::Browser;
    using Launch = std::function<bool(Browser, std::wstring&)>;
    using Copy = std::function<bool(HWND, const wchar_t*)>;
    UpgradeGuideWindow(HWND owner, std::function<bool()> acknowledge, Launch launch = static_cast<bool(*)(Browser, std::wstring&)>(browser_launch::open_extensions), Copy copy = copy_address);
    ~UpgradeGuideWindow();
    void show(std::span<const UpgradeGuideEntry> entries, const ConnectionOverview& overview);
    void refresh_language();
    void update(const ConnectionOverview& overview);
    bool translate(MSG& message);
private:
    static bool copy_address(HWND owner, const wchar_t* address);
    static INT_PTR CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    void open(Browser browser);
    void scale(UINT dpi, const RECT& bounds);
    static constexpr int controls_[]{311, 312, 313, 314, 315, IDOK};
    std::array<RECT, std::size(controls_)> layout_{};
    UINT initial_dpi_ = 96;
    LOGFONTW initial_font_{};
    HFONT scaled_font_ = nullptr;
    HWND owner_, window_ = nullptr;
    std::function<bool()> acknowledge_;
    Launch launch_;
    Copy copy_;
    std::vector<UpgradeGuideEntry> entries_;
    ConnectionOverview overview_;
    std::optional<Browser> browser_;
    bool copied_ = false, opened_ = false, save_failed_ = false;
};
}
