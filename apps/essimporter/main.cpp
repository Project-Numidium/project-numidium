#include <filesystem>
#include <iostream>
#include <stdexcept>

#include <boost/program_options.hpp>

#include <components/files/configurationmanager.hpp>

#include "importer.hpp"

namespace bpo = boost::program_options;

int main(int argc, char** argv)
{
    try
    {
        bpo::options_description desc("Syntax: numidium-essimporter --compare first.ess second.ess");
        bpo::positional_options_description positionalDesc;
        auto addOption = desc.add_options();
        addOption("help,h", "produce help message");
        addOption("mwsave,m", bpo::value<Files::MaybeQuotedPath>(), "first Morrowind .ess file");
        addOption("output,o", bpo::value<Files::MaybeQuotedPath>(), "second Morrowind .ess file (read only)");
        addOption("compare,c", "compare two .ess files");
        positionalDesc.add("mwsave", 1).add("output", 1);
        Files::ConfigurationManager::addCommonOptions(desc);

        bpo::variables_map variables;

        bpo::parsed_options parsed
            = bpo::command_line_parser(argc, argv).options(desc).positional(positionalDesc).run();
        bpo::store(parsed, variables);

        if (variables.count("help") || !variables.count("mwsave") || !variables.count("output"))
        {
            std::cout << desc;
            return 0;
        }

        bpo::notify(variables);

        Files::ConfigurationManager cfgManager(true);
        cfgManager.processPaths(variables, std::filesystem::current_path());
        cfgManager.readConfiguration(variables, desc);

        if (!variables.count("compare"))
            throw std::runtime_error("Save conversion has been removed. Use --compare to compare two .ess files.");

        ESSImport::compare(variables["mwsave"].as<Files::MaybeQuotedPath>(), variables["output"].as<Files::MaybeQuotedPath>());
    }
    catch (std::exception& e)
    {
        std::cerr << "Error: " << e.what() << std::endl;
        return 1;
    }

    return 0;
}
