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

} // namespace aafedit
