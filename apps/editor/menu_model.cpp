#include "menu.hpp"

#include <algorithm>
#include <cctype>

namespace aafedit
{

auto parseShortcut(std::string_view text) -> std::optional<Shortcut>
{
    Shortcut shortcut;
    while (!text.empty())
    {
        const auto plus = text.find('+', 1);
        const auto part = text.substr(0, plus);
        text = plus == std::string_view::npos ? std::string_view{} : text.substr(plus + 1);
        if (!text.empty() || plus != std::string_view::npos)
        {
            if (part == "CmdOrCtrl")
            {
                shortcut.primary = true;
            }
            else if (part == "Shift")
            {
                shortcut.shift = true;
            }
            else if (part == "Alt")
            {
                shortcut.alt = true;
            }
            else
            {
                return std::nullopt;
            }
            continue;
        }
        if (part.size() == 1 && std::isalnum(static_cast<unsigned char>(part.front())) != 0)
        {
            shortcut.key = std::string(1, static_cast<char>(std::tolower(static_cast<unsigned char>(part.front()))));
        }
        else if (part.size() >= 2 && part.front() == 'F' && std::ranges::all_of(part.substr(1), [](char c) -> bool { return std::isdigit(static_cast<unsigned char>(c)) != 0; }))
        {
            shortcut.key = std::string(part);
        }
        else
        {
            return std::nullopt;
        }
    }
    if (shortcut.key.empty())
    {
        return std::nullopt;
    }
    return shortcut;
}

auto shortcutLabel(const Shortcut& shortcut) -> std::string
{
    std::string out;
    if (shortcut.primary)
    {
        out += "Ctrl+";
    }
    if (shortcut.alt)
    {
        out += "Alt+";
    }
    if (shortcut.shift)
    {
        out += "Shift+";
    }
    std::string key = shortcut.key;
    if (key.size() == 1)
    {
        key[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(key[0])));
    }
    return out + key;
}

}
