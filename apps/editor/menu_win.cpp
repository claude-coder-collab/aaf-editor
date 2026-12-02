#include "menu.hpp"

#include <windows.h>

#include <string>
#include <vector>

namespace aafedit
{

namespace
{

constexpr UINT kFirstId = 1000;

struct State
{
    HWND window = nullptr;
    WNDPROC original = nullptr;
    HMENU bar = nullptr;
    const MenuHandler* handler = nullptr;
    std::vector<std::string> ids;
    std::vector<bool> enabled;
    bool guarded = false;
};

auto state() -> State&
{
    static State s;
    return s;
}

auto wide(const std::string& text) -> std::wstring
{
    if (text.empty())
    {
        return {};
    }
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size);
    return out;
}

auto escapeAmpersands(const std::string& text) -> std::string
{
    std::string out;
    for (const char c : text)
    {
        out += c;
        if (c == '&')
        {
            out += '&';
        }
    }
    return out;
}

auto CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) -> LRESULT
{
    auto& s = state();
    if (message == WM_COMMAND && HIWORD(wParam) == 0 && s.handler != nullptr)
    {
        const auto index = static_cast<std::size_t>(LOWORD(wParam)) - kFirstId;
        if (LOWORD(wParam) >= kFirstId && index < s.ids.size())
        {
            (*s.handler)(s.ids[index]);
            return 0;
        }
    }
    if (message == WM_CLOSE && s.guarded && s.handler != nullptr)
    {
        (*s.handler)("quit");
        return 0;
    }
    return CallWindowProcW(s.original, window, message, wParam, lParam);
}

void subclass(HWND window)
{
    auto& s = state();
    if (s.window == window)
    {
        return;
    }
    s.window = window;
    s.original = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&windowProc)));
}

void append(HMENU menu, const MenuItem& item)
{
    auto& s = state();
    if (item.id.empty())
    {
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        return;
    }
    std::string label = escapeAmpersands(item.label);
    if (const auto shortcut = parseShortcut(item.shortcut))
    {
        label += "\t" + shortcutLabel(*shortcut);
    }
    const auto id = kFirstId + static_cast<UINT>(s.ids.size());
    s.ids.push_back(item.id);
    s.enabled.push_back(item.enabled);
    const UINT flags = MF_STRING | (item.enabled ? MF_ENABLED : MF_GRAYED) | (item.checked.value_or(false) ? MF_CHECKED : MF_UNCHECKED);
    AppendMenuW(menu, flags, id, wide(label).c_str());
}

}

auto setMenuBar(void* window, const std::vector<Menu>& menus, const MenuHandler* handler) -> bool
{
    auto* hwnd = static_cast<HWND>(window);
    auto& s = state();
    subclass(hwnd);
    s.handler = handler;
    s.ids.clear();
    s.enabled.clear();
    HMENU bar = CreateMenu();
    for (const auto& source : menus)
    {
        HMENU menu = CreatePopupMenu();
        for (const auto& item : source.items)
        {
            append(menu, item);
        }
        if (source.id == "file")
        {
            append(menu, {});
            append(menu, { "quit", "Exit", "Alt+F4", true, std::nullopt });
        }
        AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(menu), wide("&" + escapeAmpersands(source.label)).c_str());
    }
    SetMenu(hwnd, bar);
    if (s.bar != nullptr)
    {
        DestroyMenu(s.bar);
    }
    s.bar = bar;
    DrawMenuBar(hwnd);
    return false;
}

auto activateMenuItem(const std::string& id) -> bool
{
    auto& s = state();
    for (std::size_t i = 0; i < s.ids.size(); ++i)
    {
        if (s.ids[i] == id && s.enabled[i] && s.window != nullptr)
        {
            SendMessageW(s.window, WM_COMMAND, MAKEWPARAM(kFirstId + i, 0), 0);
            return true;
        }
    }
    return false;
}

void setCloseGuard(void* window, bool guarded, const MenuHandler* handler)
{
    subclass(static_cast<HWND>(window));
    state().guarded = guarded;
    state().handler = handler;
}

}
