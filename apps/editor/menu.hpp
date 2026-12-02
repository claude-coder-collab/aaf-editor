#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace aafedit
{

struct MenuItem
{
    /// Sent to the page when chosen. Empty for a separator.
    std::string id;
    std::string label;
    /// "CmdOrCtrl+Shift+S" style: modifiers `CmdOrCtrl`, `Shift`, `Alt`, then one key.
    std::string shortcut;
    bool enabled = true;
    /// Set for an item that shows a check mark when true.
    std::optional<bool> checked;
};

struct Menu
{
    /// "file", "edit" or another name; the host adds platform items to "file" and "edit".
    std::string id;
    std::string label;
    std::vector<MenuItem> items;
};

/// A parsed `MenuItem::shortcut`: the primary modifier is Command on macOS and Ctrl elsewhere.
struct Shortcut
{
    bool primary = false;
    bool shift = false;
    bool alt = false;
    /// One lower-case letter or digit, or a key name such as "F4".
    std::string key;

    auto operator==(const Shortcut&) const -> bool = default;
};

/// Parses a shortcut; `std::nullopt` if it is empty or malformed.
[[nodiscard]] auto parseShortcut(std::string_view text) -> std::optional<Shortcut>;

/// How a shortcut reads on Windows and Linux: "Ctrl+Shift+S".
[[nodiscard]] auto shortcutLabel(const Shortcut& shortcut) -> std::string;

/// Receives the id of a chosen menu item, on the UI thread.
using MenuHandler = std::function<void(const std::string& id)>;

/// Replaces the menu bar of `window` (an NSWindow*, GtkWindow* or HWND) with `menus`, adding the platform's standard
/// items: on macOS the application menu (About, Hide, Quit as "quit"), Cut, Copy, Paste and Select All in "edit", and
/// a Window menu; elsewhere a Quit ("quit") item at the end of "file". `handler` must outlive the window. Returns true
/// if the menus handle their shortcuts themselves, so the page must not.
auto setMenuBar(void* window, const std::vector<Menu>& menus, const MenuHandler* handler) -> bool;

/// Chooses the item `id` as the user would (for the smoke test); false if there is no enabled item with that id.
auto activateMenuItem(const std::string& id) -> bool;

/// While `guarded`, closing `window` (its close button, Alt+F4, or quitting from the Dock) sends "quit" to `handler`
/// instead, so that the page can ask about unsaved changes and quit itself.
void setCloseGuard(void* window, bool guarded, const MenuHandler* handler);

}
