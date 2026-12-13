#include "exporter.hpp"

#include <fstream>
#include <iostream>
#include <sstream>

#include <Luau/Parser.h>

namespace
{
    std::string readInput(const std::string& path)
    {
        std::ostringstream buffer;
        if (path == "-")
            buffer << std::cin.rdbuf();
        else
        {
            std::ifstream input(path);
            if (!input)
                throw std::runtime_error("Cannot open " + path);
            buffer << input.rdbuf();
        }
        return buffer.str();
    }
}

int main(int argc, char** argv)
{
    if (argc != 2 && argc != 3)
    {
        std::cerr << "Usage: luau-spec-export <declarations.d.luau | -> [output.json]\n";
        return 2;
    }

    try
    {
        const std::string source = readInput(argv[1]);
        Luau::Allocator allocator;
        Luau::AstNameTable names(allocator);
        Luau::ParseOptions options;
        options.allowDeclarationSyntax = true;
        const auto parsed = Luau::Parser::parse(source.data(), source.size(), names, allocator, options);
        if (!parsed.errors.empty())
        {
            for (const auto& error : parsed.errors)
            {
                const auto& start = error.getLocation().begin;
                std::cerr << argv[1] << ':' << start.line + 1 << ':' << start.column + 1 << ": " << error.what()
                          << '\n';
            }
            return 1;
        }

        const auto json = LuaSpec::Exporter(source).generate(*parsed.root);
        if (argc == 3)
        {
            std::ofstream output(argv[2], std::ios::binary);
            output << json << '\n';
            output.close();
            if (!output)
                throw std::runtime_error(std::string("Cannot write ") + argv[2]);
        }
        else
            std::cout << json << '\n';
    }
    catch (const std::exception& error)
    {
        std::cerr << "luau-spec-export: " << error.what() << '\n';
        return 1;
    }
}
