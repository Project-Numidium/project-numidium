#include <atomic>
#include <charconv>
#include <chrono>
#include <csignal>
#include <filesystem>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <thread>

#include "content.hpp"

#include <components/network/server.hpp>

namespace
{
    std::atomic_bool sStop = false;
    static_assert(std::atomic_bool::is_always_lock_free);
    constexpr std::string_view usage
        = "Usage: openmw-server [--port PORT] [--config FILE | --content FILE --cell NAME]";

    void stop(int)
    {
        sStop.store(true, std::memory_order_relaxed);
    }

    std::uint16_t parsePort(std::string_view value)
    {
        std::uint16_t port = 0;
        const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), port);
        if (error != std::errc{} || end != value.data() + value.size() || port == 0)
            throw std::invalid_argument("Expected a port between 1 and 65535");
        return port;
    }
}

int main(int argc, char** argv)
{
    if (argc == 2 && std::string_view(argv[1]) == "--help")
    {
        std::cout << usage << "\nListen on 127.0.0.1 (default port 25565).\n"
                  << "Load one swinging door from the selected TES3 interior.\n";
        return 0;
    }

    try
    {
        std::optional<std::uint16_t> portOverride;
        std::filesystem::path configPath;
        std::filesystem::path content;
        std::string_view cell;
        if (argc % 2 == 0)
            throw std::invalid_argument(std::string(usage));
        for (int i = 1; i < argc; i += 2)
        {
            const std::string_view option(argv[i]);
            if (option == "--port")
                portOverride = parsePort(argv[i + 1]);
            else if (option == "--config")
                configPath = argv[i + 1];
            else if (option == "--content")
                content = argv[i + 1];
            else if (option == "--cell")
                cell = argv[i + 1];
            else
                throw std::invalid_argument(std::string(usage));
        }
        if (!configPath.empty() && (!content.empty() || !cell.empty()))
            throw std::invalid_argument("--config cannot be combined with --content or --cell");
        if (content.empty() != cell.empty())
            throw std::invalid_argument("--content and --cell must be supplied together");
        ServerContent::Config config;
        if (!configPath.empty())
            config = ServerContent::readConfig(configPath);
        else if (!content.empty())
        {
            config.mContent.push_back(content);
            config.mCell = cell;
        }
        const auto port = portOverride.value_or(config.mPort);
        std::optional<Network::WorldSession> world;
        if (!config.mContent.empty())
        {
            world = ServerContent::loadWorld(config);
            std::cout << "Loaded door " << world->door().mId << " in " << config.mCell << '\n';
        }

        std::signal(SIGINT, stop);
        std::signal(SIGTERM, stop);
#ifdef SIGBREAK
        std::signal(SIGBREAK, stop);
#endif
        Network::Transport transport;
        Network::Server server(transport, port, std::move(world));
        std::cout << "Listening on 127.0.0.1:" << server.port() << std::endl;
        auto nextTick = std::chrono::steady_clock::now();
        while (!sStop.load(std::memory_order_relaxed))
        {
            transport.poll();
            server.poll();
            if (const auto now = std::chrono::steady_clock::now(); now >= nextTick)
            {
                server.tick();
                nextTick = now + std::chrono::milliseconds(50);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    }
    catch (const std::exception& error)
    {
        std::cerr << "OpenMW server: " << error.what() << '\n';
        return 1;
    }
}
