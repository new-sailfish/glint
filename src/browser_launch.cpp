#include <winsock2.h>
#include <ws2tcpip.h>

#include "language.hpp"
#include "browser_launch.hpp"

#include <windows.h>

#include <algorithm>
#include <cwchar>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "normaliz.lib")

namespace glint::browser_launch {
namespace {

const wchar_t* executable_name(Browser browser) {
    return browser == Browser::Chrome ? L"chrome.exe" : L"msedge.exe";
}

const wchar_t* browser_name(Browser browser) {
    return browser == Browser::Chrome ? L"Chrome" : L"Edge";
}

bool equals_ignoring_case(std::wstring_view value, std::wstring_view expected) {
    return value.size() == expected.size() && CompareStringOrdinal(value.data(), static_cast<int>(value.size()),
        expected.data(), static_cast<int>(expected.size()), TRUE) == CSTR_EQUAL;
}

constexpr std::size_t max_command_length = 32766;

bool valid_host(std::wstring_view host) {
    if (host.empty()) return false;
    if (host.front() == L'[') {
        if (host.back() != L']') return false;
        IN6_ADDR address{};
        return InetPtonW(AF_INET6, std::wstring(host.substr(1, host.size() - 2)).c_str(), &address) == 1;
    }
    wchar_t ascii[256]{};
    const int length = IdnToAscii(IDN_USE_STD3_ASCII_RULES, host.data(), static_cast<int>(host.size()), ascii, 255);
    if (length <= 0) return false;
    std::wstring_view name(ascii, length);
    if (name.ends_with(L'.')) name.remove_suffix(1);
    if (name.empty() || name.size() > 253) return false;
    const auto last = name.substr(name.rfind(L'.') + 1);
    const bool numeric = !last.empty() && last.find_first_not_of(L"0123456789") == last.npos;
    const bool hex = last.size() >= 2 && (last.starts_with(L"0x") || last.starts_with(L"0X")) &&
        last.find_first_not_of(L"0123456789abcdefABCDEF", 2) == last.npos;
    if (!numeric && !hex) return true;
    IN_ADDR address{};
    return InetPtonW(AF_INET, std::wstring(name).c_str(), &address) == 1;
}

bool valid_authority(std::wstring_view authority) {
    if (authority.empty() || authority.find_first_of(L"@%") != authority.npos) return false;
    const auto bracket = authority.find(L']');
    if (authority.starts_with(L'[') && bracket == authority.npos) return false;
    const auto split = authority.starts_with(L'[') ? bracket + 1 : authority.find(L':');
    if (!valid_host(authority.substr(0, split))) return false;
    if (split == authority.npos || split == authority.size()) return true;
    if (authority[split] != L':' || split + 1 == authority.size()) return false;
    unsigned port = 0;
    for (const auto digit : authority.substr(split + 1)) {
        if (digit < L'0' || digit > L'9') return false;
        port = port * 10 + (digit - L'0');
        if (port > 65535) return false;
    }
    return true;
}

bool is_web_address(std::wstring_view url) {
    if (url.empty() || url.size() > max_command_length || std::any_of(url.begin(), url.end(), [](wchar_t ch) {
            return ch <= L' ' || (ch >= 0x7f && ch <= 0x9f) || ch == L'"' || ch == L'\\';
        })) return false;
    const auto delimiter = url.find(L"://");
    if (delimiter == std::wstring_view::npos) return false;
    const auto scheme = url.substr(0, delimiter);
    if (!equals_ignoring_case(scheme, L"http") && !equals_ignoring_case(scheme, L"https")) return false;
    const auto address = url.substr(delimiter + 3);
    const auto authority = address.substr(0, address.find_first_of(L"/?#"));
    return valid_authority(authority);
}

std::wstring new_window_command(const std::filesystem::path& executable, std::wstring_view url) {
    return L"\"" + executable.wstring() + L"\" --new-window \"" + std::wstring(url) + L"\"";
}

std::wstring read_app_path(detail::RegistryHive hive, detail::RegistryView view, const wchar_t* executable) {
    const std::wstring key_path = L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\" + std::wstring(executable);
    const HKEY root = hive == detail::RegistryHive::CurrentUser ? HKEY_CURRENT_USER : HKEY_LOCAL_MACHINE;
    const REGSAM access = KEY_QUERY_VALUE | (view == detail::RegistryView::View64 ? KEY_WOW64_64KEY : KEY_WOW64_32KEY);
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, key_path.c_str(), 0, access, &key) != ERROR_SUCCESS) return {};
    // RegGetValue expands REG_EXPAND_SZ before returning the executable path.
    constexpr DWORD flags = RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ;
    DWORD bytes = 0;
    std::wstring value;
    if (RegGetValueW(key, nullptr, nullptr, flags, nullptr, nullptr, &bytes) == ERROR_SUCCESS &&
        bytes >= sizeof(wchar_t) && bytes <= 32768 * sizeof(wchar_t)) {
        value.resize(bytes / sizeof(wchar_t), L'\0');
        if (RegGetValueW(key, nullptr, nullptr, flags, nullptr, value.data(), &bytes) != ERROR_SUCCESS) value.clear();
    }
    RegCloseKey(key);
    if (!value.empty()) value.resize(wcsnlen(value.c_str(), value.size()));
    return value;
}

std::wstring read_environment(const wchar_t* name) {
    const DWORD count = GetEnvironmentVariableW(name, nullptr, 0);
    if (count == 0) return {};
    std::wstring value(count, L'\0');
    const DWORD copied = GetEnvironmentVariableW(name, value.data(), count);
    if (copied == 0 || copied >= count) return {};
    value.resize(copied);
    return value;
}

detail::SearchSources system_sources() {
    return {read_app_path, read_environment, [](const std::filesystem::path& path) {
        const DWORD attributes = GetFileAttributesW(path.c_str());
        return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
    }};
}

std::uint32_t launch_process(const std::filesystem::path& executable, const std::wstring& arguments) {
    // lpApplicationName pins the browser even if its path contains spaces. The
    // quoted argv[0] is still necessary for the browser's own command parser.
    auto command = arguments;
    STARTUPINFOW startup{sizeof(startup)};
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_SHOWNORMAL;
    PROCESS_INFORMATION process{};
    const auto directory = executable.parent_path().wstring();
    if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        directory.c_str(), &startup, &process)) {
        const DWORD error = GetLastError();
        return error != ERROR_SUCCESS ? error : ERROR_GEN_FAILURE;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return ERROR_SUCCESS;
}

std::wstring system_error(std::uint32_t code) {
    wchar_t* text = nullptr;
    const DWORD count = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
        FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, i18n::message_language(), reinterpret_cast<wchar_t*>(&text), 0, nullptr);
    std::wstring result = count ? std::wstring(text, count) : std::wstring{};
    if (text) LocalFree(text);
    while (!result.empty() && (result.back() == L'\r' || result.back() == L'\n' || result.back() == L' ')) result.pop_back();
    return result;
}

std::filesystem::path candidate_path(std::wstring value, Browser browser, const detail::SearchSources& sources) {
    const auto first = value.find_first_not_of(L" \t\r\n");
    if (first == std::wstring::npos) return {};
    value = value.substr(first, value.find_last_not_of(L" \t\r\n") - first + 1);
    if (value.size() >= 2 && value.front() == L'"' && value.back() == L'"') value = value.substr(1, value.size() - 2);
    if (value.find_first_of(L"\"\r\n") != std::wstring::npos || value.find(L'\0') != std::wstring::npos) return {};
    const std::filesystem::path path(value);
    if (!path.is_absolute() || _wcsicmp(path.filename().c_str(), executable_name(browser)) != 0) return {};
    return sources.is_file(path) ? path : std::filesystem::path{};
}

} // namespace

const wchar_t* extension_page(Browser browser) {
    return browser == Browser::Chrome ? L"chrome://extensions/" : L"edge://extensions/";
}

std::filesystem::path find_executable(Browser browser) {
    return detail::find_executable(browser, system_sources());
}

bool open_extensions(Browser browser, std::wstring& error) {
    return detail::open_extensions(browser, error, system_sources(), launch_process);
}

bool open_history(std::wstring_view browser, std::wstring_view url, std::wstring& error) {
    return detail::open_history(browser, url, error, system_sources(), launch_process);
}

namespace detail {

std::filesystem::path find_executable(Browser browser, const SearchSources& sources) {
    for (const auto hive : {RegistryHive::CurrentUser, RegistryHive::LocalMachine}) {
        for (const auto view : {RegistryView::View64, RegistryView::View32}) {
            const auto path = candidate_path(sources.app_path(hive, view, executable_name(browser)), browser, sources);
            if (!path.empty()) return path;
        }
    }
    const auto relative = browser == Browser::Chrome
        ? L"Google\\Chrome\\Application\\chrome.exe" : L"Microsoft\\Edge\\Application\\msedge.exe";
    for (const auto* variable : {L"LOCALAPPDATA", L"ProgramW6432", L"ProgramFiles", L"ProgramFiles(x86)"}) {
        const auto root = sources.environment(variable);
        if (root.empty()) continue;
        const auto path = candidate_path((std::filesystem::path(root) / relative).wstring(), browser, sources);
        if (!path.empty()) return path;
    }
    return {};
}

std::wstring command_line(const std::filesystem::path& executable, Browser browser) {
    (void)browser;
    // Chromium filters privileged chrome:// and edge:// pages supplied by an
    // external command line. Open a neutral window; the guide copies the page
    // address for the user to paste into the browser's address bar.
    return new_window_command(executable, L"about:blank");
}

bool open_history(std::wstring_view browser, std::wstring_view url, std::wstring& error,
                  const SearchSources& sources, const Launcher& launch) {
    if (!is_web_address(url)) {
        error = i18n::text(L"The saved address must be an HTTP or HTTPS URL.", L"历史地址必须是 HTTP 或 HTTPS 网址。");
        return false;
    }
    const bool chrome = equals_ignoring_case(browser, L"chrome");
    if (!chrome && !equals_ignoring_case(browser, L"edge")) {
        error = i18n::text(L"The saved page is not from Chrome or Edge.", L"历史页面不是来自 Chrome 或 Edge。");
        return false;
    }
    auto kind = chrome ? Browser::Chrome : Browser::Edge;
    auto executable = find_executable(kind, sources);
    if (executable.empty()) {
        kind = chrome ? Browser::Edge : Browser::Chrome;
        executable = find_executable(kind, sources);
    }
    if (executable.empty()) {
        error = i18n::text(L"Could not find an installed Chrome or Edge browser.", L"未找到已安装的 Chrome 或 Edge 浏览器。");
        return false;
    }
    const auto command = L"\"" + executable.wstring() + L"\" --new-window -- \"" + std::wstring(url) + L"\"";
    if (command.size() > max_command_length) {
        error = i18n::text(L"The saved address is too long to open.", L"历史地址过长，无法打开。");
        return false;
    }
    const auto code = launch(executable, command);
    if (code == ERROR_SUCCESS) {
        error.clear();
        return true;
    }
    error = i18n::text(L"Could not open the saved page in ", L"无法在 ") + std::wstring(browser_name(kind)) +
        i18n::text(L" (Windows error ", L" 中打开历史页面（Windows 错误 ") + std::to_wstring(code);
    const auto description = system_error(code);
    if (!description.empty()) error += i18n::text(L": ", L"：") + description;
    error += i18n::text(L").", L"）。");
    return false;
}

bool open_extensions(Browser browser, std::wstring& error, const SearchSources& sources, const Launcher& launch) {
    error.clear();
    const auto executable = find_executable(browser, sources);
    if (executable.empty()) {
        error = i18n::text(L"Could not find ", L"未找到 ") + std::wstring(browser_name(browser)) +
            i18n::text(L". Check that it is installed, or open it manually and paste this address:\r\n", L"。请确认已安装，也可手动启动该浏览器，在地址栏粘贴：\r\n") + extension_page(browser);
        return false;
    }
    const auto code = launch(executable, command_line(executable, browser));
    if (code == ERROR_SUCCESS) return true;
    error = i18n::text(L"Could not open ", L"无法打开 ") + std::wstring(browser_name(browser)) + i18n::text(L" (Windows error ", L"（Windows 错误 ") + std::to_wstring(code);
    const auto description = system_error(code);
    if (!description.empty()) error += i18n::text(L": ", L"：") + description;
    error += i18n::text(L").\r\nOpen the browser manually and paste this address:\r\n", L"）。\r\n请手动启动该浏览器，在地址栏粘贴：\r\n") + std::wstring(extension_page(browser));
    return false;
}

} // namespace detail
} // namespace glint::browser_launch
