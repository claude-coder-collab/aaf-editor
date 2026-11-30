#pragma once

#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace aaf::rpc
{

/// The volume a folder is on, as macOS names it: Pro Tools writes media URLs as `file:///<name>/<path from root>`.
struct Volume
{
    std::string name;
    std::filesystem::path root;
};

/// The files under a folder (and its subfolders), by file name, for relinking media.
class MediaFolder
{
public:
    /// Lists `folder` recursively, skipping hidden entries and stopping after `limit` files.
    explicit MediaFolder(const std::filesystem::path& folder, std::size_t limit = 200'000);

    /// The file standing in for `original`: one with the same name (else the same name ignoring case), preferring
    /// one whose parent folder has the same name as the original's.
    [[nodiscard]] auto find(const std::filesystem::path& original) const -> std::optional<std::filesystem::path>;

    [[nodiscard]] auto fileCount() const -> std::size_t { return count_; }
    /// True if the listing stopped at the limit.
    [[nodiscard]] auto truncated() const -> bool { return truncated_; }

private:
    std::map<std::string, std::vector<std::filesystem::path>> byName_;
    std::map<std::string, std::vector<std::filesystem::path>> byLowerName_;
    std::size_t count_ = 0;
    bool truncated_ = false;
};

/// True if a decoded `file:` URL path is in Pro Tools' volume form (`/Macintosh HD/Users/...`): its first component is
/// not a directory at the root of this machine. Always false on Windows.
[[nodiscard]] auto isVolumeForm(const std::filesystem::path& path) -> bool;

/// The URL for `file`, written the way `originalUrl` was: in volume form when the original was and `volume` (the
/// volume `file` is on) is known, else as a standard `file://` URL.
[[nodiscard]] auto relinkedUrl(std::string_view originalUrl, const std::filesystem::path& file, const std::optional<Volume>& volume) -> std::string;

}
