#include "upgrade_window.hpp"
#include "ui_theme.hpp"

namespace glint {
using i18n::text;
UpgradeGuideWindow::UpgradeGuideWindow(HWND owner, std::function<bool()> acknowledge, Launch launch, Copy copy)
    : owner_(owner), acknowledge_(std::move(acknowledge)), launch_(std::move(launch)), copy_(std::move(copy)) {}
UpgradeGuideWindow::~UpgradeGuideWindow() { if (window_) DestroyWindow(window_); }
void UpgradeGuideWindow::scale(UINT dpi, const RECT& bounds) {
    SetWindowPos(window_, nullptr, bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top, SWP_NOACTIVATE | SWP_NOZORDER);
    auto scaled = [&](LONG value) { return MulDiv(value, dpi, initial_dpi_); };
    auto spec = initial_font_; spec.lfHeight = scaled(spec.lfHeight);
    auto font = CreateFontIndirectW(&spec);
    for (size_t index = 0; index < layout_.size(); ++index) {
        const auto& rect = layout_[index]; auto control = GetDlgItem(window_, controls_[index]);
        MoveWindow(control, scaled(rect.left), scaled(rect.top), scaled(rect.right - rect.left), scaled(rect.bottom - rect.top), TRUE);
        if (font) SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    }
    if (font) { if (scaled_font_) DeleteObject(scaled_font_); scaled_font_ = font; }
}
bool UpgradeGuideWindow::copy_address(HWND owner, const wchar_t* address) {
    if (!OpenClipboard(owner)) return false;
    const auto bytes = (wcslen(address) + 1) * sizeof(wchar_t);
    auto memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    bool copied = false;
    if (memory) {
        if (auto data = GlobalLock(memory)) {
            memcpy(data, address, bytes); GlobalUnlock(memory);
            copied = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory);
        }
        if (!copied) GlobalFree(memory);
    }
    CloseClipboard(); return copied;
}
void UpgradeGuideWindow::open(Browser browser) {
    browser_ = browser;
    copied_ = copy_(window_, browser_launch::extension_page(browser));
    std::wstring error;
    opened_ = launch_(browser, error);
    refresh_language();
}
void UpgradeGuideWindow::show(std::span<const UpgradeGuideEntry> entries, const ConnectionOverview& overview) {
    entries_.assign(entries.begin(), entries.end()); overview_ = overview;
    if (!window_) window_ = CreateDialogParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(310), owner_, proc, reinterpret_cast<LPARAM>(this));
    if (!window_) return;
    browser_.reset(); save_failed_ = false;
    refresh_language(); ShowWindow(window_, SW_SHOWNORMAL); SetForegroundWindow(window_);
}
void UpgradeGuideWindow::update(const ConnectionOverview& overview) {
    overview_ = overview;
    std::wstring status = text(L"Connected profiles", L"已连接的配置文件");
    for (const auto& profile : overview_.profiles()) {
        if (profile.state != ProfileConnectionState::connected) continue;
        status += L"\r\n" + profile.name() + L": ";
        status += profile.needs_reload() ? text(L"Reload needed", L"待重新加载") : text(L"Updated to ", L"已更新至 ");
        if (!profile.needs_reload()) status += profile.extension_version + L" ✓";
    }
    if (!overview_.connected_count()) status += text(L": none", L"：暂无");
    SetDlgItemTextW(window_, 312, status.c_str());
}
void UpgradeGuideWindow::refresh_language() {
    if (!window_) return;
    SetWindowTextW(window_, text(L"Glint · Extension update guide", L"Glint · 扩展升级引导"));
    std::wstring body;
    for (const auto& entry : entries_) {
        if (!body.empty()) body += L"\r\n\r\n";
        body += text(entry.title_en, entry.title_zh); body += L"\r\n"; body += text(entry.body_en, entry.body_zh);
    }
    SetDlgItemTextW(window_, 311, body.c_str()); update(overview_);
    SetDlgItemTextW(window_, 313, text(L"Open Chrome and copy extensions URL", L"打开 Chrome 并复制扩展页地址"));
    SetDlgItemTextW(window_, 314, text(L"Open Edge and copy extensions URL", L"打开 Edge 并复制扩展页地址"));
    SetDlgItemTextW(window_, IDOK, text(L"Done, don't show again", L"我已完成，不再提示"));
    std::wstring feedback;
    if (browser_) {
        feedback = opened_ ? text(L"Browser opened. ", L"已打开浏览器。") : text(L"Open the browser manually. ", L"请手动打开浏览器。");
        if (copied_) feedback += text(L"Address copied: press Ctrl+L, Ctrl+V, then Enter. ", L"已复制地址，请按 Ctrl+L → Ctrl+V → 回车进入扩展管理页。 ");
        else feedback += std::wstring(text(L"Copy failed. Enter ", L"复制失败，请输入 ")) + browser_launch::extension_page(*browser_) + L". ";
        feedback += text(L"Click Reload on the Glint card.", L"点击 Glint 卡片上的“重新加载”。");
    }
    if (save_failed_) feedback = text(L"Could not save guide preferences. Check the cache directory and retry.", L"无法保存引导状态，请检查缓存目录后重试。");
    SetDlgItemTextW(window_, 315, feedback.c_str());
}
bool UpgradeGuideWindow::translate(MSG& message) {
    return window_ && IsWindowVisible(window_) && (message.hwnd == window_ || IsChild(window_, message.hwnd)) && IsDialogMessageW(window_, &message);
}
INT_PTR CALLBACK UpgradeGuideWindow::proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    auto self = reinterpret_cast<UpgradeGuideWindow*>(GetWindowLongPtrW(hwnd, DWLP_USER));
    if (message == WM_INITDIALOG) {
        self = reinterpret_cast<UpgradeGuideWindow*>(lparam); SetWindowLongPtrW(hwnd, DWLP_USER, lparam);
        self->window_ = hwnd;
        self->initial_dpi_ = GetDpiForWindow(hwnd);
        GetObjectW(reinterpret_cast<HFONT>(SendDlgItemMessageW(hwnd, IDOK, WM_GETFONT, 0, 0)), sizeof(LOGFONTW), &self->initial_font_);
        SetDialogDpiChangeBehavior(hwnd, DDC_DISABLE_ALL, DDC_DISABLE_ALL);
        for (size_t index = 0; index < self->layout_.size(); ++index) {
            auto& rect = self->layout_[index]; GetWindowRect(GetDlgItem(hwnd, controls_[index]), &rect);
            MapWindowPoints(nullptr, hwnd, reinterpret_cast<POINT*>(&rect), 2);
        }
        for (int id : {313, 314, IDOK}) ui::style_button(GetDlgItem(hwnd, id), id == IDOK);
        return TRUE;
    }
    if (!self) return FALSE;
    if (message == WM_CLOSE || (message == WM_COMMAND && (LOWORD(wparam) == IDOK || LOWORD(wparam) == IDCANCEL))) {
        if (self->acknowledge_()) DestroyWindow(hwnd);
        else { self->save_failed_ = true; self->refresh_language(); }
        return TRUE;
    }
    if (message == WM_COMMAND && (LOWORD(wparam) == 313 || LOWORD(wparam) == 314)) {
        self->open(LOWORD(wparam) == 313 ? Browser::Chrome : Browser::Edge); return TRUE;
    }
    if (message == WM_DPICHANGED) { self->scale(HIWORD(wparam), *reinterpret_cast<RECT*>(lparam)); return TRUE; }
    if (message == WM_NCDESTROY) {
        self->window_ = nullptr;
        if (self->scaled_font_) { DeleteObject(self->scaled_font_); self->scaled_font_ = nullptr; }
    }
    return FALSE;
}
}
