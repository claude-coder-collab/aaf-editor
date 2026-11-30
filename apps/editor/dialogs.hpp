#pragma once

#include <optional>
#include <string>

namespace aafedit
{

/// Native file and message dialogs, run modally on the UI thread. `anyFile` offers every file instead of AAF files.
[[nodiscard]] auto openFileDialog(const std::string& title, bool anyFile) -> std::optional<std::string>;
[[nodiscard]] auto saveFileDialog(const std::string& title, const std::string& suggested, bool anyFile) -> std::optional<std::string>;
/// Asks a question with an `ok` button and Cancel; true if the user chose `ok`.
[[nodiscard]] auto confirmDialog(const std::string& message, const std::string& detail, const std::string& ok) -> bool;

}
