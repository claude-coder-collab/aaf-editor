#include "menu.hpp"

#import <AppKit/AppKit.h>
#include <objc/runtime.h>

@interface AafMenuTarget : NSObject
@property (nonatomic) const aafedit::MenuHandler* handler;
@property (nonatomic) BOOL guarded;
@end

@implementation AafMenuTarget
- (void)choose:(NSMenuItem*)item
{
    if (self.handler != nullptr && [item.representedObject isKindOfClass:NSString.class])
    {
        (*self.handler)(static_cast<NSString*>(item.representedObject).UTF8String);
    }
}

- (BOOL)validateMenuItem:(NSMenuItem*)item
{
    return item.tag != 0;
}
@end

namespace
{

AafMenuTarget* target()
{
    static AafMenuTarget* shared = [[AafMenuTarget alloc] init];
    return shared;
}

auto ns(const std::string& text) -> NSString*
{
    return [NSString stringWithUTF8String:text.c_str()];
}

auto standardItem(NSString* title, SEL action, NSString* key, NSEventModifierFlags modifiers = NSEventModifierFlagCommand) -> NSMenuItem*
{
    NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:title action:action keyEquivalent:key];
    item.keyEquivalentModifierMask = modifiers;
    return item;
}

auto itemFor(const aafedit::MenuItem& source) -> NSMenuItem*
{
    if (source.id.empty())
    {
        return [NSMenuItem separatorItem];
    }
    NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:ns(source.label) action:@selector(choose:) keyEquivalent:@""];
    item.target = target();
    item.representedObject = ns(source.id);
    item.tag = source.enabled ? 1 : 0;
    if (source.checked)
    {
        item.state = *source.checked ? NSControlStateValueOn : NSControlStateValueOff;
    }
    if (const auto shortcut = aafedit::parseShortcut(source.shortcut))
    {
        NSEventModifierFlags flags = 0;
        flags |= shortcut->primary ? NSEventModifierFlagCommand : 0;
        flags |= shortcut->shift ? NSEventModifierFlagShift : 0;
        flags |= shortcut->alt ? NSEventModifierFlagOption : 0;
        item.keyEquivalent = ns(shortcut->key);
        item.keyEquivalentModifierMask = flags;
    }
    return item;
}

auto quitItem() -> aafedit::MenuItem
{
    return {"quit", "Quit AAF Editor", "CmdOrCtrl+Q", true, std::nullopt};
}

auto applicationMenu() -> NSMenu*
{
    NSMenu* menu = [[NSMenu alloc] initWithTitle:@"AAF Editor"];
    [menu addItem:standardItem(@"About AAF Editor", @selector(orderFrontStandardAboutPanel:), @"", 0)];
    [menu addItem:[NSMenuItem separatorItem]];
    NSMenuItem* services = [[NSMenuItem alloc] initWithTitle:@"Services" action:nil keyEquivalent:@""];
    services.submenu = [[NSMenu alloc] initWithTitle:@"Services"];
    NSApp.servicesMenu = services.submenu;
    [menu addItem:services];
    [menu addItem:[NSMenuItem separatorItem]];
    [menu addItem:standardItem(@"Hide AAF Editor", @selector(hide:), @"h")];
    [menu addItem:standardItem(@"Hide Others", @selector(hideOtherApplications:), @"h", NSEventModifierFlagCommand | NSEventModifierFlagOption)];
    [menu addItem:standardItem(@"Show All", @selector(unhideAllApplications:), @"", 0)];
    [menu addItem:[NSMenuItem separatorItem]];
    [menu addItem:itemFor(quitItem())];
    return menu;
}

void addEditingItems(NSMenu* menu)
{
    [menu addItem:[NSMenuItem separatorItem]];
    [menu addItem:standardItem(@"Cut", @selector(cut:), @"x")];
    [menu addItem:standardItem(@"Copy", @selector(copy:), @"c")];
    [menu addItem:standardItem(@"Paste", @selector(paste:), @"v")];
    [menu addItem:standardItem(@"Select All", @selector(selectAll:), @"a")];
}

auto windowMenu() -> NSMenu*
{
    NSMenu* menu = [[NSMenu alloc] initWithTitle:@"Window"];
    [menu addItem:standardItem(@"Minimize", @selector(performMiniaturize:), @"m")];
    [menu addItem:standardItem(@"Zoom", @selector(performZoom:), @"", 0)];
    NSApp.windowsMenu = menu;
    return menu;
}

void addSubmenu(NSMenu* bar, NSMenu* menu)
{
    NSMenuItem* holder = [[NSMenuItem alloc] initWithTitle:menu.title action:nil keyEquivalent:@""];
    holder.submenu = menu;
    [bar addItem:holder];
}

auto findItem(NSMenu* menu, NSString* id) -> NSMenuItem*
{
    for (NSMenuItem* item in menu.itemArray)
    {
        if ([item.representedObject isEqual:id])
        {
            return item;
        }
        if (item.submenu != nil)
        {
            if (NSMenuItem* found = findItem(item.submenu, id))
            {
                return found;
            }
        }
    }
    return nil;
}

auto windowShouldClose(id /*self*/, SEL /*command*/, NSWindow* /*window*/) -> BOOL
{
    AafMenuTarget* t = target();
    if (!t.guarded || t.handler == nullptr)
    {
        return YES;
    }
    (*t.handler)("quit");
    return NO;
}

auto applicationShouldTerminate(id /*self*/, SEL /*command*/, NSApplication* /*app*/) -> NSApplicationTerminateReply
{
    AafMenuTarget* t = target();
    if (!t.guarded || t.handler == nullptr)
    {
        return NSTerminateNow;
    }
    (*t.handler)("quit");
    return NSTerminateCancel;
}

void addMethod(id object, SEL selector, IMP implementation, const char* types)
{
    if (object != nil && ![object respondsToSelector:selector])
    {
        class_addMethod([object class], selector, implementation, types);
    }
}

} // namespace

namespace aafedit
{

auto setMenuBar(void* /*window*/, const std::vector<Menu>& menus, const MenuHandler* handler) -> bool
{
    target().handler = handler;
    NSMenu* bar = [[NSMenu alloc] initWithTitle:@""];
    addSubmenu(bar, applicationMenu());
    for (const auto& source : menus)
    {
        NSMenu* menu = [[NSMenu alloc] initWithTitle:ns(source.label)];
        for (const auto& item : source.items)
        {
            [menu addItem:itemFor(item)];
        }
        if (source.id == "edit")
        {
            addEditingItems(menu);
        }
        addSubmenu(bar, menu);
    }
    addSubmenu(bar, windowMenu());
    NSApp.mainMenu = bar;
    return true;
}

auto activateMenuItem(const std::string& id) -> bool
{
    NSMenuItem* item = findItem(NSApp.mainMenu, ns(id));
    if (item == nil || item.tag == 0)
    {
        return false;
    }
    [target() choose:item];
    return true;
}

void setCloseGuard(void* window, bool guarded, const MenuHandler* handler)
{
    target().guarded = guarded;
    target().handler = handler;
    static const bool installed = [window]
    {
        auto* w = (__bridge NSWindow*)window;
        addMethod(w.delegate, @selector(windowShouldClose:), reinterpret_cast<IMP>(&windowShouldClose), "c@:@");
        addMethod(NSApp.delegate, @selector(applicationShouldTerminate:), reinterpret_cast<IMP>(&applicationShouldTerminate), "Q@:@");
        return true;
    }();
    (void)installed;
}

} // namespace aafedit
