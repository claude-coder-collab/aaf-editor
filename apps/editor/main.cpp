#include "dialogs.hpp"
#include "menu.hpp"
#include "settings.hpp"
#include "view.hpp"
#include "worker.hpp"

#include <aaf/rpc/server.hpp>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace aaf::embedded
{
auto indexHtml() -> std::string_view;
}

namespace
{

using aaf::rpc::Json;

constexpr const char* kUsage = "usage: aafedit [file.aaf] [--debug] [--smoke-test file.aaf] [--version]\n";

void printLine(std::FILE* stream, const std::string& text)
{
    (void) std::fputs(text.c_str(), stream);
    (void) std::fputs("\n", stream);
}

struct Options
{
    std::string file;
    std::string smokeFile;
    bool debug = false;
    bool version = false;
};

auto parse(std::span<char*> argv) -> std::optional<Options>
{
    Options options;
    for (std::size_t i = 1; i < argv.size(); ++i)
    {
        const std::string_view arg = argv[i];
        if (arg == "--debug")
        {
            options.debug = true;
        }
        else if (arg == "--version")
        {
            options.version = true;
        }
        else if (arg == "--smoke-test" && i + 1 < argv.size())
        {
            options.smokeFile = argv[++i];
        }
        else if (!arg.starts_with("-") && options.file.empty())
        {
            options.file = arg;
        }
        else
        {
            return std::nullopt;
        }
    }
    return options;
}

auto parseMenus(const Json& json) -> std::vector<aafedit::Menu>
{
    std::vector<aafedit::Menu> menus;
    for (const auto& m : json)
    {
        aafedit::Menu menu{ m.value("id", std::string{}), m.value("label", std::string{}), {} };
        for (const auto& item : m.value("items", Json::array()))
        {
            const auto checked = item.find("checked");
            menu.items.push_back(
                { item.value("id", std::string{}),
                    item.value("label", std::string{}),
                    item.value("shortcut", std::string{}),
                    item.value("enabled", true),
                    checked != item.end() && checked->is_boolean() ? std::optional<bool>{ checked->get<bool>() } : std::nullopt }
            );
        }
        menus.push_back(std::move(menu));
    }
    return menus;
}

struct Host
{
    aafedit::View& view;
    const aafedit::MenuHandler& menuHandler;
    int& exitCode;
    aafedit::Settings& settings;
    bool smoke = false;
};

auto hostCommand(Host& host, const std::string& command, const Json& options) -> Json
{
    auto& view = host.view;
    const bool data = options.value("data", false);
    if (command == "openDialog")
    {
        const auto chosen = aafedit::openFileDialog(data ? "Choose a file" : "Open AAF file", data);
        return chosen ? Json(*chosen) : Json(nullptr);
    }
    if (command == "saveDialog")
    {
        const auto chosen = aafedit::saveFileDialog(data ? "Save file" : "Save AAF file", options.value("suggested", std::string{}), data);
        return chosen ? Json(*chosen) : Json(nullptr);
    }
    if (command == "chooseFolder")
    {
        const auto chosen = aafedit::chooseFolderDialog(options.value("title", std::string("Choose a folder")));
        return chosen ? Json(*chosen) : Json(nullptr);
    }
    if (command == "volumeOf")
    {
        const auto volume = aafedit::volumeOf(options.value("path", std::string{}));
        return volume ? Json{ { "name", volume->name }, { "root", volume->root } } : Json(nullptr);
    }
    if (command == "prompt")
    {
        if (!aafedit::hasNativePrompt())
        {
            return { { "fallback", true } };
        }
        const auto text = aafedit::promptDialog(options.value("message", std::string{}), options.value("initial", std::string{}));
        return { { "text", text ? Json(*text) : Json(nullptr) } };
    }
    if (command == "confirm")
    {
        return aafedit::confirmDialog(options.value("message", std::string{}), options.value("detail", std::string{}), options.value("ok", std::string("OK")));
    }
    if (command == "setMenu")
    {
        const bool native = aafedit::setMenuBar(view.window(), parseMenus(options.value("menus", Json::array())), &host.menuHandler);
        aafedit::setCloseGuard(view.window(), options.value("guardClose", false), &host.menuHandler);
        return { { "nativeShortcuts", native } };
    }
    if (command == "simulateMenu" && host.smoke)
    {
        return aafedit::activateMenuItem(options.value("id", std::string{}));
    }
    if (command == "simulateDrop" && host.smoke)
    {
        const auto path = std::filesystem::absolute(std::filesystem::path(options.value("path", std::string{}))).u8string();
        view.drop(std::string(path.begin(), path.end()));
        return nullptr;
    }
    if (command == "getSetting")
    {
        return host.settings.get(options.value("key", std::string{}));
    }
    if (command == "setSetting")
    {
        return host.settings.set(options.value("key", std::string{}), options.value("value", Json(nullptr)));
    }
    if (command == "setTitle")
    {
        view.setTitle(options.value("title", std::string("AAF Editor")));
        return nullptr;
    }
    if (command == "quit")
    {
        host.exitCode = options.value("code", 0);
        if (const auto message = options.value("message", std::string{}); !message.empty())
        {
            printLine(host.exitCode == 0 ? stdout : stderr, message);
        }
        view.terminate();
        return nullptr;
    }
    return { { "error", "unknown host command" } };
}

auto run(std::span<char*> argv) -> int
{
    const auto options = parse(argv);
    if (!options)
    {
        (void) std::fputs(kUsage, stderr);
        return 2;
    }
    if (options->version)
    {
        printLine(stdout, std::string("aafedit ") + AAF_VERSION);
        return 0;
    }
    std::atomic<bool> closing = false;
    aafedit::View view(options->debug);
    view.setTitle("AAF Editor");
    view.setSize(1400, 900);

    aafedit::Worker worker;
    aaf::rpc::Server server;
    int exitCode = 0;
    std::atomic<bool> smokeFinished = false;
    const aafedit::MenuHandler menuHandler = [&view](const std::string& id) -> void {
        view.eval("window.__aafMenu && window.__aafMenu(" + Json(id).dump() + ")");
    };
    const bool smoke = !options->smokeFile.empty();
    const auto settingsFolder = smoke ? std::filesystem::path{} : aafedit::settingsDirectory();
    aafedit::Settings settings(settingsFolder.empty() ? settingsFolder : settingsFolder / "settings.json");
    Host host{ view, menuHandler, exitCode, settings, smoke };

    server.setEventSink([&view, &closing](const std::string& method, const Json& params) -> void {
        const auto js = "window.__aafEvent && window.__aafEvent(" + Json{ { "method", method }, { "params", params } }.dump() + ")";
        view.dispatch([&view, &closing, js] -> void {
            if (!closing)
            {
                view.eval(js);
            }
        });
    });

    view.bind(
        "aafRpc",
        [&](const std::string& id, const std::string& request) -> void {
            if (closing)
            {
                return;
            }
            worker.post([&, id, request] -> void {
                std::string response;
                try
                {
                    const auto args = Json::parse(request);
                    response = server.handle(args.at(0).get<std::string>());
                } catch (const std::exception& e)
                {
                    response = Json{ { "jsonrpc", "2.0" }, { "id", nullptr }, { "error", { { "code", -32603 }, { "message", e.what() } } } }.dump();
                }
                if (!closing)
                {
                    view.resolve(id, response);
                }
            });
        }
    );

    view.bind(
        "aafHost",
        [&](const std::string& id, const std::string& request) -> void {
            Json result;
            try
            {
                const auto args = Json::parse(request);
                const auto command = args.empty() ? std::string{} : args.at(0).get<std::string>();
                const Json commandOptions = args.size() > 1 && args.at(1).is_object() ? args.at(1) : Json::object();
                if (command == "quit")
                {
                    smokeFinished = true;
                    closing = true;
                }
                result = hostCommand(host, command, commandOptions);
            } catch (const std::exception& e)
            {
                result = { { "error", e.what() } };
            }
            view.resolve(id, result.dump());
        }
    );

    view.onFileDrop([&view](const std::string& path) -> void {
        aafedit::focusWindow(view.window());
        try
        {
            view.eval("window.__aafOpenFile && window.__aafOpenFile(" + Json(path).dump() + ")");
        } catch (const std::exception& e)
        {
            printLine(stderr, std::string("aafedit: cannot open the dropped file: ") + e.what());
        }
    });

    if (!options->file.empty())
    {
        const auto path = std::filesystem::absolute(options->file).string();
        worker.post([&server, path] -> void {
            if (auto opened = server.call("doc.open", { { "path", path } }); !opened)
            {
                printLine(stderr, "aafedit: " + aaf::to_string(opened.error()));
            }
        });
    }

    std::jthread watchdog;
    if (!options->smokeFile.empty())
    {
        view.init("window.__aafSmoke = " + Json{ { "file", std::filesystem::absolute(options->smokeFile).string() } }.dump() + ";");
        watchdog = std::jthread([&view, &smokeFinished, &exitCode](const std::stop_token& stop) -> void {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
            while (!stop.stop_requested() && std::chrono::steady_clock::now() < deadline)
            {
                if (smokeFinished)
                {
                    return;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            if (!smokeFinished && !stop.stop_requested())
            {
                (void) std::fputs("aafedit: smoke test timed out\n", stderr);
                exitCode = 3;
                view.dispatch([&view] -> void { view.terminate(); });
            }
        });
    }

    view.setHtml(std::string(aaf::embedded::indexHtml()));
    view.run();
    // Calls can still arrive while the window is torn down; ignore them, and finish the worker while the server and
    // the view it reports to are both alive.
    closing = true;
    worker.stop();
    if (watchdog.joinable())
    {
        watchdog.request_stop();
        watchdog.join();
    }
    return exitCode;
}

}

auto main(int argc, char** argv) -> int
{
    try
    {
        return run(std::span(argv, static_cast<std::size_t>(argc)));
    } catch (const std::exception& e)
    {
        (void) std::fputs("aafedit: ", stderr);
        (void) std::fputs(e.what(), stderr);
        (void) std::fputs("\n", stderr);
        return 1;
    }
}
