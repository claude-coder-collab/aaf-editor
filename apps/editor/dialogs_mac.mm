#include "dialogs.hpp"

#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

namespace aafedit
{

namespace
{

auto ns(const std::string& text) -> NSString*
{
    return [NSString stringWithUTF8String:text.c_str()];
}

void restrictToAaf(NSSavePanel* panel, bool anyFile)
{
    if (!anyFile)
    {
        UTType* aaf = [UTType typeWithFilenameExtension:@"aaf"];
        if (aaf != nil)
        {
            panel.allowedContentTypes = @[ aaf ];
        }
    }
}

} // namespace

auto openFileDialog(const std::string& title, bool anyFile) -> std::optional<std::string>
{
    NSOpenPanel* panel = [NSOpenPanel openPanel];
    panel.message = ns(title);
    panel.canChooseFiles = YES;
    panel.canChooseDirectories = NO;
    panel.allowsMultipleSelection = NO;
    restrictToAaf(panel, anyFile);
    if ([panel runModal] != NSModalResponseOK || panel.URL.path == nil)
    {
        return std::nullopt;
    }
    return std::string(panel.URL.path.UTF8String);
}

auto saveFileDialog(const std::string& title, const std::string& suggested, bool anyFile) -> std::optional<std::string>
{
    NSSavePanel* panel = [NSSavePanel savePanel];
    panel.message = ns(title);
    panel.canCreateDirectories = YES;
    restrictToAaf(panel, anyFile);
    if (!suggested.empty())
    {
        NSURL* url = [NSURL fileURLWithPath:ns(suggested)];
        panel.directoryURL = url.URLByDeletingLastPathComponent;
        panel.nameFieldStringValue = url.lastPathComponent;
    }
    if ([panel runModal] != NSModalResponseOK || panel.URL.path == nil)
    {
        return std::nullopt;
    }
    return std::string(panel.URL.path.UTF8String);
}

auto confirmDialog(const std::string& message, const std::string& detail, const std::string& ok) -> bool
{
    NSAlert* alert = [[NSAlert alloc] init];
    alert.alertStyle = NSAlertStyleWarning;
    alert.messageText = ns(message);
    alert.informativeText = ns(detail);
    [alert addButtonWithTitle:ns(ok)];
    [alert addButtonWithTitle:@"Cancel"];
    return [alert runModal] == NSAlertFirstButtonReturn;
}

auto chooseFolderDialog(const std::string& title) -> std::optional<std::string>
{
    NSOpenPanel* panel = [NSOpenPanel openPanel];
    panel.message = ns(title);
    panel.prompt = @"Choose";
    panel.canChooseFiles = NO;
    panel.canChooseDirectories = YES;
    panel.allowsMultipleSelection = NO;
    if ([panel runModal] != NSModalResponseOK || panel.URL.path == nil)
    {
        return std::nullopt;
    }
    return std::string(panel.URL.path.UTF8String);
}

auto volumeOf(const std::string& path) -> std::optional<VolumeInfo>
{
    NSURL* url = [NSURL fileURLWithPath:ns(path)];
    NSString* name = nil;
    NSURL* root = nil;
    if (![url getResourceValue:&name forKey:NSURLVolumeNameKey error:nil] || ![url getResourceValue:&root forKey:NSURLVolumeURLKey error:nil] || name == nil || root.path == nil)
    {
        return std::nullopt;
    }
    return VolumeInfo{name.UTF8String, root.path.UTF8String};
}

auto hasNativePrompt() -> bool
{
    return true;
}

auto promptDialog(const std::string& message, const std::string& initial) -> std::optional<std::string>
{
    NSAlert* alert = [[NSAlert alloc] init];
    alert.messageText = ns(message);
    [alert addButtonWithTitle:@"OK"];
    [alert addButtonWithTitle:@"Cancel"];
    NSTextField* field = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 320, 24)];
    field.stringValue = ns(initial);
    alert.accessoryView = field;
    alert.window.initialFirstResponder = field;
    if ([alert runModal] != NSAlertFirstButtonReturn)
    {
        return std::nullopt;
    }
    return std::string(field.stringValue.UTF8String);
}

} // namespace aafedit
