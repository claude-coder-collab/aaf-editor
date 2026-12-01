#include "menu.hpp"

#include <catch2/catch_test_macros.hpp>

using aafedit::parseShortcut;
using aafedit::Shortcut;
using aafedit::shortcutLabel;

TEST_CASE("Menu shortcuts parse modifiers and one key", "[editor][menu]")
{
    CHECK(parseShortcut("CmdOrCtrl+O") == Shortcut{ true, false, false, "o" });
    CHECK(parseShortcut("CmdOrCtrl+Shift+S") == Shortcut{ true, true, false, "s" });
    CHECK(parseShortcut("Alt+F4") == Shortcut{ false, false, true, "F4" });
    CHECK(parseShortcut("Z") == Shortcut{ false, false, false, "z" });
    CHECK_FALSE(parseShortcut(""));
    CHECK_FALSE(parseShortcut("CmdOrCtrl+"));
    CHECK_FALSE(parseShortcut("Meta+O"));
    CHECK_FALSE(parseShortcut("CmdOrCtrl+Enter"));
}

TEST_CASE("Menu shortcuts read as Windows and Linux show them", "[editor][menu]")
{
    CHECK(shortcutLabel({ true, true, false, "s" }) == "Ctrl+Shift+S");
    CHECK(shortcutLabel({ false, false, true, "F4" }) == "Alt+F4");
    CHECK(shortcutLabel({ true, false, true, "z" }) == "Ctrl+Alt+Z");
}
