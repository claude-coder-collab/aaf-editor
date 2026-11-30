#include <aaf/rpc/file_url.hpp>
#include <aaf/rpc/media_relink.hpp>

#include <algorithm>
#include <cctype>
#include <system_error>

namespace aaf::rpc
{

namespace
{

auto lower(std::string text) -> std::string
{
    std::ranges::transform(text, text.begin(), [](unsigned char c) -> char { return static_cast<char>(std::tolower(c)); });
    return text;
}

auto utf8(const std::filesystem::path& p) -> std::string
{
    const auto u8 = p.u8string();
    return { u8.begin(), u8.end() };
}

auto pick(const std::vector<std::filesystem::path>& candidates, const std::filesystem::path& original) -> std::filesystem::path
{
    const auto parent = original.parent_path().filename();
    const auto same = std::ranges::find_if(candidates, [&](const std::filesystem::path& c) -> bool { return c.parent_path().filename() == parent; });
    return same != candidates.end() ? *same : candidates.front();
}

}

MediaFolder::MediaFolder(const std::filesystem::path& folder, std::size_t limit)
{
    std::error_code ec;
    auto it = std::filesystem::recursive_directory_iterator(folder, std::filesystem::directory_options::skip_permission_denied, ec);
    for (const auto end = std::filesystem::recursive_directory_iterator(); !ec && it != end; it.increment(ec))
    {
        const auto name = utf8(it->path().filename());
        if (name.starts_with("."))
        {
            if (it->is_directory(ec))
            {
                it.disable_recursion_pending();
            }
            continue;
        }
        if (!it->is_regular_file(ec))
        {
            continue;
        }
        if (count_ >= limit)
        {
            truncated_ = true;
            break;
        }
        byName_[name].push_back(it->path());
        byLowerName_[lower(name)].push_back(it->path());
        ++count_;
    }
}

auto MediaFolder::find(const std::filesystem::path& original) const -> std::optional<std::filesystem::path>
{
    const auto name = utf8(original.filename());
    if (const auto exact = byName_.find(name); exact != byName_.end())
    {
        return pick(exact->second, original);
    }
    if (const auto folded = byLowerName_.find(lower(name)); folded != byLowerName_.end())
    {
        return pick(folded->second, original);
    }
    return std::nullopt;
}

auto isVolumeForm(const std::filesystem::path& path) -> bool
{
#ifdef _WIN32
    (void) path;
    return false;
#else
    const auto first = path.relative_path().begin();
    if (!path.is_absolute() || first == path.relative_path().end())
    {
        return false;
    }
    std::error_code ec;
    return !std::filesystem::is_directory(std::filesystem::path("/") / *first, ec);
#endif
}

auto relinkedUrl(std::string_view originalUrl, const std::filesystem::path& file, const std::optional<Volume>& volume) -> std::string
{
    const auto original = fileUrlToPath(originalUrl);
    if (volume && original && isVolumeForm(*original))
    {
        const auto inVolume = file.lexically_relative(volume->root);
        if (!inVolume.empty() && *inVolume.begin() != "..")
        {
            return pathToFileUrl(std::filesystem::path("/") / std::filesystem::path(std::u8string(volume->name.begin(), volume->name.end())) / inVolume);
        }
    }
    return pathToFileUrl(file);
}

}
