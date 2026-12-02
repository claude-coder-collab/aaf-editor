#include "menu.hpp"

#include <gtk/gtk.h>

#include <string>

namespace aafedit
{

namespace
{

struct State
{
    GtkWindow* window = nullptr;
    GtkWidget* box = nullptr;
    GtkWidget* bar = nullptr;
    GtkAccelGroup* accelerators = nullptr;
    const MenuHandler* handler = nullptr;
    bool guarded = false;
};

auto state() -> State&
{
    static State s;
    return s;
}

void activated(GtkMenuItem* item, gpointer /*data*/)
{
    const auto* id = static_cast<const char*>(g_object_get_data(G_OBJECT(item), "aaf-id"));
    if (id != nullptr && state().handler != nullptr)
    {
        (*state().handler)(id);
    }
}

auto deleteEvent(GtkWidget* /*widget*/, GdkEvent* /*event*/, gpointer /*data*/) -> gboolean
{
    auto& s = state();
    if (!s.guarded || s.handler == nullptr)
    {
        return FALSE;
    }
    (*s.handler)("quit");
    return TRUE;
}

/// Moves the window's content (the web view) into a vertical box under a menu bar, once.
void prepare(GtkWindow* window)
{
    auto& s = state();
    if (s.window == window)
    {
        return;
    }
    s.window = window;
    GtkWidget* content = gtk_bin_get_child(GTK_BIN(window));
    s.box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    if (content != nullptr)
    {
        g_object_ref(content);
        gtk_container_remove(GTK_CONTAINER(window), content);
        gtk_box_pack_end(GTK_BOX(s.box), content, TRUE, TRUE, 0);
        g_object_unref(content);
    }
    gtk_container_add(GTK_CONTAINER(window), s.box);
    gtk_widget_show(s.box);
    s.accelerators = gtk_accel_group_new();
    gtk_window_add_accel_group(window, s.accelerators);
    g_signal_connect(window, "delete-event", G_CALLBACK(deleteEvent), nullptr);
}

auto accelerator(const Shortcut& shortcut, guint& key, GdkModifierType& modifiers) -> bool
{
    std::string spec;
    spec += shortcut.primary ? "<Primary>" : "";
    spec += shortcut.shift ? "<Shift>" : "";
    spec += shortcut.alt ? "<Alt>" : "";
    spec += shortcut.key;
    gtk_accelerator_parse(spec.c_str(), &key, &modifiers);
    return key != 0;
}

void append(GtkWidget* menu, const MenuItem& source)
{
    GtkWidget* item = nullptr;
    if (source.id.empty())
    {
        item = gtk_separator_menu_item_new();
    }
    else
    {
        if (source.checked)
        {
            item = gtk_check_menu_item_new_with_label(source.label.c_str());
            gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(item), *source.checked ? TRUE : FALSE);
        }
        else
        {
            item = gtk_menu_item_new_with_label(source.label.c_str());
        }
        g_object_set_data_full(G_OBJECT(item), "aaf-id", g_strdup(source.id.c_str()), g_free);
        g_signal_connect(item, "activate", G_CALLBACK(activated), nullptr);
        gtk_widget_set_sensitive(item, source.enabled ? TRUE : FALSE);
        guint key = 0;
        GdkModifierType modifiers = GDK_SHIFT_MASK;
        if (const auto shortcut = parseShortcut(source.shortcut); shortcut && accelerator(*shortcut, key, modifiers))
        {
            gtk_widget_add_accelerator(item, "activate", state().accelerators, key, modifiers, GTK_ACCEL_VISIBLE);
        }
    }
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
}

auto findItem(GtkWidget* shell, const std::string& id) -> GtkWidget*
{
    GtkWidget* found = nullptr;
    GList* children = gtk_container_get_children(GTK_CONTAINER(shell));
    for (const GList* l = children; l != nullptr && found == nullptr; l = l->next)
    {
        auto* child = static_cast<GtkWidget*>(l->data);
        const auto* childId = static_cast<const char*>(g_object_get_data(G_OBJECT(child), "aaf-id"));
        if (childId != nullptr && id == childId)
        {
            found = child;
        }
        else if (GTK_IS_MENU_ITEM(child))
        {
            if (GtkWidget* submenu = gtk_menu_item_get_submenu(GTK_MENU_ITEM(child)))
            {
                found = findItem(submenu, id);
            }
        }
    }
    g_list_free(children);
    return found;
}

}

auto setMenuBar(void* window, const std::vector<Menu>& menus, const MenuHandler* handler) -> bool
{
    auto& s = state();
    prepare(static_cast<GtkWindow*>(window));
    s.handler = handler;
    if (s.bar != nullptr)
    {
        gtk_widget_destroy(s.bar);
    }
    s.bar = gtk_menu_bar_new();
    for (const auto& source : menus)
    {
        GtkWidget* menu = gtk_menu_new();
        gtk_menu_set_accel_group(GTK_MENU(menu), s.accelerators);
        for (const auto& item : source.items)
        {
            append(menu, item);
        }
        if (source.id == "file")
        {
            append(menu, {});
            append(menu, { "quit", "Quit", "CmdOrCtrl+Q", true, std::nullopt });
        }
        GtkWidget* holder = gtk_menu_item_new_with_label(source.label.c_str());
        gtk_menu_item_set_submenu(GTK_MENU_ITEM(holder), menu);
        gtk_menu_shell_append(GTK_MENU_SHELL(s.bar), holder);
    }
    gtk_box_pack_start(GTK_BOX(s.box), s.bar, FALSE, FALSE, 0);
    gtk_widget_show_all(s.bar);
    return true;
}

auto activateMenuItem(const std::string& id) -> bool
{
    auto& s = state();
    GtkWidget* item = s.bar == nullptr ? nullptr : findItem(s.bar, id);
    if (item == nullptr || gtk_widget_get_sensitive(item) == FALSE)
    {
        return false;
    }
    gtk_menu_item_activate(GTK_MENU_ITEM(item));
    return true;
}

void setCloseGuard(void* window, bool guarded, const MenuHandler* handler)
{
    prepare(static_cast<GtkWindow*>(window));
    state().guarded = guarded;
    state().handler = handler;
}

}
