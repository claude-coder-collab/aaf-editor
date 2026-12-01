#pragma once

#include <optional>
#include <string>

namespace aafedit
{

/// Native file and message dialogs, run modally on the UI thread. `anyFile` offers every file instead of AAF files.
[[nodiscard]] auto openFileDialog(const std::string& title, bool anyFile) -> std::optional<std::string>;
[[nodiscard]] auto saveFileDialog(const std::string& title, const std::string& suggested, bool anyFile) -> std::optional<std::string>;
/// Asks for a folder; `std::nullopt` if cancelled.
[[nodiscard]] auto chooseFolderDialog(const std::string& title) -> std::optional<std::string>;
/// The name and root path of the volume `path` is on, as Pro Tools writes them in media URLs; macOS only.
struct VolumeInfo
{
    std::string name;
    std::string root;
};
[[nodiscard]] auto volumeOf(const std::string& path) -> std::optional<VolumeInfo>;
/// True where `promptDialog` is native; elsewhere the page's own `prompt` works and is used instead.
[[nodiscard]] auto hasNativePrompt() -> bool;
/// Asks for a line of text, starting with `initial`; `std::nullopt` if cancelled.
[[nodiscard]] auto promptDialog(const std::string& message, const std::string& initial) -> std::optional<std::string>;
/// Asks a question with an `ok` button and Cancel; true if the user chose `ok`.
[[nodiscard]] auto confirmDialog(const std::string& message, const std::string& detail, const std::string& ok) -> bool;

}
