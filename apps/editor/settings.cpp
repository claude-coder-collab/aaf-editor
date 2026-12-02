#include "settings.hpp"

#include <cstdlib>
#include <fstream>
#include <system_error>
#include <utility>

namespace aafedit
{

auto posixSettingsDirectory(const EnvironmentLookup& environment, bool apple) -> std::filesystem::path
{
    const auto home = environment("HOME");
    if (apple)
    {
        return home ? std::filesystem::path(*home) / "Library" / "Application Support" / "AAF Editor" : std::filesystem::path{};
    }
    if (const auto config = environment("XDG_CONFIG_HOME"); config && std::filesystem::path(*config).is_absolute())
    {
        return std::filesystem::path(*config) / "aaf-editor";
    }
    return home ? std::filesystem::path(*home) / ".config" / "aaf-editor" : std::filesystem::path{};
}

auto settingsDirectory() -> std::filesystem::path
{
#ifdef _WIN32
    wchar_t* value = nullptr;
    std::size_t length = 0;
    if (_wdupenv_s(&value, &length, L"APPDATA") != 0 || value == nullptr)
    {
        return {};
    }
    std::filesystem::path directory = std::filesystem::path(value) / L"AAF Editor";
    std::free(value);
    return directory;
#else
    const auto environment = [](const std::string& name) -> std::optional<std::string> {
        const char* value = std::getenv(name.c_str()); // NOLINT(concurrency-mt-unsafe)
        return value != nullptr && *value != '\0' ? std::optional<std::string>{ value } : std::nullopt;
    };
    #ifdef __APPLE__
    constexpr bool apple = true;
    #else
    constexpr bool apple = false;
    #endif
    return posixSettingsDirectory(environment, apple);
#endif
}

Settings::Settings(std::filesystem::path file) :
    file_(std::move(file))
{
    if (file_.empty())
    {
        return;
    }
    std::ifstream in(file_);
    if (!in)
    {
        return;
    }
    auto parsed = aaf::rpc::Json::parse(in, nullptr, false);
    if (parsed.is_object())
    {
        values_ = std::move(parsed);
    }
}

auto Settings::get(const std::string& key) const -> aaf::rpc::Json
{
    const auto found = values_.find(key);
    return found == values_.end() ? aaf::rpc::Json(nullptr) : *found;
}

auto Settings::set(const std::string& key, aaf::rpc::Json value) -> bool
{
    values_[key] = std::move(value);
    if (file_.empty())
    {
        return true;
    }
    std::error_code ec;
    std::filesystem::create_directories(file_.parent_path(), ec);
    auto temporary = file_;
    temporary += ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out << values_.dump(2) << '\n';
        if (!out.flush())
        {
            return false;
        }
    }
    std::filesystem::rename(temporary, file_, ec);
    return !ec;
}

}
