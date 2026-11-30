#include "dialogs.hpp"

#include <portable-file-dialogs.h>

#include <vector>

namespace aafedit
{

namespace
{

auto fileFilter(bool anyFile) -> std::vector<std::string>
{
    if (anyFile)
    {
        return { "All files", "*" };
    }
    return { "AAF files", "*.aaf *.AAF", "All files", "*" };
}

}

auto openFileDialog(const std::string& title, bool anyFile) -> std::optional<std::string>
{
    const auto chosen = pfd::open_file(title, "", fileFilter(anyFile)).result();
    return chosen.empty() ? std::nullopt : std::optional(chosen.front());
}

auto saveFileDialog(const std::string& title, const std::string& suggested, bool anyFile) -> std::optional<std::string>
{
    auto chosen = pfd::save_file(title, suggested, fileFilter(anyFile), pfd::opt::none).result();
    return chosen.empty() ? std::nullopt : std::optional(std::move(chosen));
}

auto confirmDialog(const std::string& message, const std::string& detail, const std::string& /*ok*/) -> bool
{
    return pfd::message(message, detail, pfd::choice::ok_cancel, pfd::icon::warning).result() == pfd::button::ok;
}

auto chooseFolderDialog(const std::string& title) -> std::optional<std::string>
{
    auto chosen = pfd::select_folder(title, "").result();
    return chosen.empty() ? std::nullopt : std::optional(std::move(chosen));
}

auto volumeOf(const std::string& /*path*/) -> std::optional<VolumeInfo>
{
    return std::nullopt;
}

auto hasNativePrompt() -> bool
{
    return false;
}

auto promptDialog(const std::string& /*message*/, const std::string& /*initial*/) -> std::optional<std::string>
{
    return std::nullopt;
}

}
