#pragma once

#include <aaf/rpc/json_value.hpp>

#include <filesystem>
#include <functional>
#include <optional>
#include <string>

namespace aafedit
{

/// Reads an environment variable; `std::nullopt` if it is unset or empty.
using EnvironmentLookup = std::function<std::optional<std::string>(const std::string& name)>;

/// Where a macOS or Linux user's settings go: `~/Library/Application Support/AAF Editor` on macOS, otherwise
/// `$XDG_CONFIG_HOME/aaf-editor` or `~/.config/aaf-editor`. Empty without a home directory.
[[nodiscard]] auto posixSettingsDirectory(const EnvironmentLookup& environment, bool apple) -> std::filesystem::path;

/// The current user's settings directory for this platform (`%APPDATA%\AAF Editor` on Windows); empty if unknown.
[[nodiscard]] auto settingsDirectory() -> std::filesystem::path;

/// User settings kept as the top-level keys of one JSON file.
class Settings
{
public:
    /// Reads `file` if it exists and holds a JSON object. An empty path keeps settings in memory only.
    explicit Settings(std::filesystem::path file);

    /// The value of `key`, or null.
    [[nodiscard]] auto get(const std::string& key) const -> aaf::rpc::Json;

    /// Sets `key` and rewrites the file, creating its directory; false if the file could not be written.
    auto set(const std::string& key, aaf::rpc::Json value) -> bool;

private:
    std::filesystem::path file_;
    aaf::rpc::Json values_ = aaf::rpc::Json::object();
};

}
