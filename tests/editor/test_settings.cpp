#include "settings.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <map>
#include <string>

using aafedit::posixSettingsDirectory;
using aafedit::Settings;
using Json = aaf::rpc::Json;

namespace
{

auto lookup(std::map<std::string, std::string> values) -> aafedit::EnvironmentLookup
{
    return [values = std::move(values)](const std::string& name) -> std::optional<std::string> {
        const auto found = values.find(name);
        return found == values.end() ? std::nullopt : std::optional<std::string>{ found->second };
    };
}

auto scratch(const std::string& name) -> std::filesystem::path
{
    const auto directory = std::filesystem::temp_directory_path() / "aaf-editor-settings-test" / name;
    std::filesystem::remove_all(directory);
    return directory;
}

}

TEST_CASE("Settings directories follow each platform's convention", "[editor][settings]")
{
    CHECK(posixSettingsDirectory(lookup({ { "HOME", "/Users/a" } }), true) == std::filesystem::path("/Users/a/Library/Application Support/AAF Editor"));
    CHECK(posixSettingsDirectory(lookup({ { "HOME", "/home/a" } }), false) == std::filesystem::path("/home/a/.config/aaf-editor"));
    CHECK(posixSettingsDirectory(lookup({ { "HOME", "/home/a" }, { "XDG_CONFIG_HOME", "/cfg" } }), false) == std::filesystem::path("/cfg/aaf-editor"));
    CHECK(posixSettingsDirectory(lookup({ { "HOME", "/home/a" }, { "XDG_CONFIG_HOME", "relative" } }), false) == std::filesystem::path("/home/a/.config/aaf-editor"));
    CHECK(posixSettingsDirectory(lookup({}), false).empty());
    CHECK(posixSettingsDirectory(lookup({}), true).empty());
}

TEST_CASE("Settings persist to a JSON file", "[editor][settings]")
{
    const auto file = scratch("persist") / "nested" / "settings.json";
    {
        Settings settings(file);
        CHECK(settings.get("layout").is_null());
        CHECK(settings.set("layout", Json{ { "left", 300 } }));
        CHECK(settings.set("other", 1));
    }
    const Settings reopened(file);
    CHECK(reopened.get("layout") == Json{ { "left", 300 } });
    CHECK(reopened.get("other") == 1);
    CHECK_FALSE(std::filesystem::exists(std::filesystem::path(file) += ".tmp"));
}

TEST_CASE("Settings ignore an unreadable file and work in memory without one", "[editor][settings]")
{
    const auto directory = scratch("corrupt");
    std::filesystem::create_directories(directory);
    const auto file = directory / "settings.json";
    std::ofstream(file) << "{ not json";
    Settings corrupt(file);
    CHECK(corrupt.get("layout").is_null());
    CHECK(corrupt.set("layout", 2));
    CHECK(Settings(file).get("layout") == 2);

    Settings memory({});
    CHECK(memory.set("layout", 3));
    CHECK(memory.get("layout") == 3);
}
