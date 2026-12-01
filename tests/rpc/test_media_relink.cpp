#include "fixtures.hpp"

#include <aaf/core/document.hpp>
#include <aaf/rpc/file_url.hpp>
#include <aaf/rpc/media_relink.hpp>
#include <aaf/rpc/server.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <random>
#include <string>
#include <vector>

using namespace aaf;
using namespace aaf::rpc;

namespace
{

struct TempDir
{
    std::filesystem::path path = std::filesystem::temp_directory_path() / std::format("aaf-relink-{}", std::random_device{}());
    TempDir() { std::filesystem::create_directories(path); }
    ~TempDir()
    {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
    TempDir(const TempDir&) = delete;
    TempDir(TempDir&&) = delete;
    auto operator=(const TempDir&) -> TempDir& = delete;
    auto operator=(TempDir&&) -> TempDir& = delete;
};

void touch(const std::filesystem::path& file)
{
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file) << "x";
}

auto call(Server& server, const std::string& method, const Json& params) -> Json
{
    return Json::parse(server.handle(Json{ { "jsonrpc", "2.0" }, { "id", 1 }, { "method", method }, { "params", params } }.dump()));
}

}

TEST_CASE("A media folder finds files by name, preferring the original's parent folder name", "[rpc][relink]")
{
    const TempDir dir;
    touch(dir.path / "a" / "Audio Files" / "mono_01.wav");
    touch(dir.path / "b" / "mono_01.wav");
    touch(dir.path / "c" / "Stereo.WAV");
    touch(dir.path / ".hidden" / "secret.wav");
    const MediaFolder media(dir.path);
    CHECK(media.fileCount() == 3);
    CHECK_FALSE(media.truncated());
    CHECK(media.find("/Volumes/Old/Audio Files/mono_01.wav") == dir.path / "a" / "Audio Files" / "mono_01.wav");
    CHECK(media.find("/elsewhere/stereo.wav") == dir.path / "c" / "Stereo.WAV");
    CHECK_FALSE(media.find("/x/secret.wav"));
    CHECK_FALSE(media.find("/x/missing.wav"));
    CHECK(MediaFolder(dir.path, 1).truncated());
}

TEST_CASE("Relinked URLs keep Pro Tools' volume form", "[rpc][relink]")
{
#ifndef _WIN32
    CHECK(isVolumeForm("/Macintosh HD/Users/Shared/x.wav"));
    CHECK_FALSE(isVolumeForm("/tmp/x.wav"));
    const Volume volume{ "Media Drive", "/Volumes/Media Drive" };
    CHECK(relinkedUrl("file:///Macintosh%20HD/Users/x.wav", "/Volumes/Media Drive/Session/Audio Files/x.wav", volume) == "file:///Media%20Drive/Session/Audio%20Files/x.wav");
    CHECK(relinkedUrl("file:///Macintosh%20HD/Users/x.wav", "/Users/me/x.wav", Volume{ "Macintosh HD", "/" }) == "file:///Macintosh%20HD/Users/me/x.wav");
    CHECK(relinkedUrl("file:///tmp/x.wav", "/Volumes/Media Drive/x.wav", volume) == "file:///Volumes/Media%20Drive/x.wav");
    CHECK(relinkedUrl("file:///Macintosh%20HD/Users/x.wav", "/tmp/x.wav", std::nullopt) == "file:///tmp/x.wav");
#endif
}

TEST_CASE("Relinking to a folder rewrites the locators whose files it holds", "[rpc][relink]")
{
    const TempDir dir;
    for (const auto* name : { "mono_01.wav", "mono_02.wav", "stereo_01.L.wav" })
    {
        touch(dir.path / "Audio Files" / name);
    }
    Server server;
    const auto path = (test::fixturesDir() / "protools/split_mono_linked.aaf").string();
    REQUIRE(call(server, "doc.open", { { "path", path } }).contains("result"));
    const auto folder = dir.path.string();
    const auto response = call(server, "timeline.op", { { "op", "relinkToFolder" }, { "folder", folder }, { "volume", { { "name", "Test Volume" }, { "root", dir.path.parent_path().string() } } } });
    INFO(response.dump());
    REQUIRE(response.contains("result"));
    const auto& r = response["result"];
    CHECK(r["count"] == 3);
    CHECK(r["locators"] == 21);
    CHECK(r["missing"].size() == 18);
    CHECK(r["searched"] == 3);
    const auto saved = dir.path / "relinked.aaf";
    REQUIRE(call(server, "doc.saveAs", { { "path", saved.string() } }).contains("result"));
    const auto doc = Document::open(saved);
    REQUIRE(doc);
    std::vector<std::string> urls;
    const auto* locator = doc->model().findClassByName("NetworkLocator");
    for (ObjectId i = 0; i < doc->objectCount(); ++i)
    {
        if (doc->isAttached(i) && doc->model().isA(doc->object(i).classId, locator->id))
        {
            urls.push_back(doc->value(i, "NetworkLocator", "URLString")->as<std::string>());
        }
    }
#ifndef _WIN32
    const auto expected = pathToFileUrl(std::filesystem::path("/Test Volume") / dir.path.filename() / "Audio Files" / "mono_01.wav");
    CHECK(std::ranges::count(urls, expected) == 1);
#endif
    CHECK(std::ranges::count_if(urls, [](const std::string& u) { return u.starts_with("file:///Macintosh%20HD/"); }) == 18);
    CHECK(call(server, "timeline.op", { { "op", "relinkToFolder" }, { "folder", (dir.path / "nope").string() } }).contains("error"));
}
