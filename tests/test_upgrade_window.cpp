#include "upgrade_window.hpp"
#include <cassert>

int main() {
    using namespace glint;
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const auto owner = CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, nullptr, nullptr);
    assert(owner);
    int confirmed = 0, opened = 0, copied = 0;
    std::wstring address;
    {
        UpgradeGuideWindow guide(owner, [&] { ++confirmed; return true; }, [&](auto browser, auto&) {
            assert(address == browser_launch::extension_page(browser)); ++opened; return true;
        }, [&](HWND, const wchar_t* value) { address = value; ++copied; return true; });
        auto show = [&] {
            guide.show(kUpgradeGuides, {});
            auto dialog = GetWindow(owner, GW_ENABLEDPOPUP);
            assert(dialog && dialog != owner && GetDlgItem(dialog, IDOK)); return dialog;
        };
        HWND dialog = show();
        for (auto dpi : {96, 144, 192}) {
            RECT bounds{}; GetWindowRect(dialog, &bounds);
            const int previous = dpi == 96 ? GetDpiForWindow(dialog) : dpi == 144 ? 96 : 144;
            bounds.right = bounds.left + MulDiv(bounds.right - bounds.left, dpi, previous);
            bounds.bottom = bounds.top + MulDiv(bounds.bottom - bounds.top, dpi, previous);
            SendMessageW(dialog, WM_DPICHANGED, MAKEWPARAM(dpi, dpi), reinterpret_cast<LPARAM>(&bounds));
            RECT done{}, edge{}; GetWindowRect(GetDlgItem(dialog, IDOK), &done); GetWindowRect(GetDlgItem(dialog, 314), &edge);
            assert(done.top >= edge.bottom && done.bottom > done.top);
        }
        for (int button : {313, 314}) SendDlgItemMessageW(dialog, button, BM_CLICK, 0, 0);
        assert(opened == 2 && copied == 2);
        i18n::current_language = i18n::Language::Chinese; guide.refresh_language();
        wchar_t caption[128]{}; GetWindowTextW(dialog, caption, 128);
        assert(std::wstring(caption).find(L"扩展升级引导") != std::wstring::npos);
        SendMessageW(dialog, WM_CLOSE, 0, 0); assert(confirmed == 1);
        dialog = show(); SendDlgItemMessageW(dialog, IDOK, BM_CLICK, 0, 0); assert(confirmed == 2);
        dialog = show(); MSG key{GetDlgItem(dialog, IDOK), WM_KEYDOWN, VK_ESCAPE};
        assert(guide.translate(key) && confirmed == 3);
        show();
    }
    assert(confirmed == 3);
    DestroyWindow(owner);
}
