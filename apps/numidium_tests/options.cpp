#include "apps/numidium/options.hpp"

#include <components/files/configurationmanager.hpp>
#include <components/files/conversion.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <boost/program_options/options_description.hpp>
#include <boost/program_options/variables_map.hpp>

#include <algorithm>
#include <array>
#include <string>
#include <utility>
#include <vector>

namespace
{
    using namespace testing;
    using namespace Numidium;

    namespace bpo = boost::program_options;

    template <class T, std::size_t size>
    std::string makeString(const T (&range)[size])
    {
        static_assert(size > 0);
        return std::string(std::begin(range), std::end(range) - 1);
    }

    template <class... Args>
    std::vector<std::string> generateSupportedCharacters(Args&&... args)
    {
        std::vector<std::string> result;
        (result.emplace_back(makeString(args)), ...);
        for (int i = 1; i <= std::numeric_limits<char>::max(); ++i)
            if (i != '&' && i != '"' && i != ' ' && i != '\n')
                result.push_back(std::string(1, static_cast<char>(i)));
        return result;
    }

    MATCHER_P(IsPath, v, "")
    {
        return Files::pathToUnicodeString(arg) == v;
    }

    template <class T>
    void parseArgs(const T& arguments, bpo::variables_map& variables, bpo::options_description& description)
    {
        Files::parseArgs(static_cast<int>(arguments.size()), arguments.data(), variables, description);
    }

    TEST(NumidiumOptionsFromArguments, should_support_equality_to_separate_flag_and_value)
    {
        bpo::options_description description = makeOptionsDescription();
        const std::array arguments{ "numidium", "--data-local=save.dat" };
        bpo::variables_map variables;
        parseArgs(arguments, variables, description);
        EXPECT_EQ(Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), "save.dat");
    }

    TEST(NumidiumOptionsFromArguments, should_support_single_word_data_local_path)
    {
        bpo::options_description description = makeOptionsDescription();
        const std::array arguments{ "numidium", "--data-local", "save.dat" };
        bpo::variables_map variables;
        parseArgs(arguments, variables, description);
        EXPECT_EQ(Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), "save.dat");
    }

    TEST(NumidiumOptionsFromArguments, should_support_multi_component_data_local_path)
    {
        bpo::options_description description = makeOptionsDescription();
        const std::array arguments{ "numidium", "--data-local", "/home/user/numidium/save.dat" };
        bpo::variables_map variables;
        parseArgs(arguments, variables, description);
        EXPECT_EQ(Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()),
            "/home/user/numidium/save.dat");
    }

    TEST(NumidiumOptionsFromArguments, should_support_windows_multi_component_data_local_path)
    {
        bpo::options_description description = makeOptionsDescription();
        const std::array arguments{ "numidium", "--data-local", R"(C:\Numidium\save.dat)" };
        bpo::variables_map variables;
        parseArgs(arguments, variables, description);
        EXPECT_EQ(Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()),
            R"(C:\Numidium\save.dat)");
    }

    TEST(NumidiumOptionsFromArguments, should_support_data_local_path_with_spaces)
    {
        bpo::options_description description = makeOptionsDescription();
        const std::array arguments{ "numidium", "--data-local", "my save.dat" };
        bpo::variables_map variables;
        parseArgs(arguments, variables, description);
        EXPECT_EQ(
            Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), "my save.dat");
    }

    TEST(NumidiumOptionsFromArguments, should_support_data_local_path_with_octothorpe)
    {
        bpo::options_description description = makeOptionsDescription();
        const std::array arguments{ "numidium", "--data-local", "my#save.dat" };
        bpo::variables_map variables;
        parseArgs(arguments, variables, description);
        EXPECT_EQ(
            Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), "my#save.dat");
    }

    TEST(NumidiumOptionsFromArguments, should_support_data_local_path_with_at_sign)
    {
        bpo::options_description description = makeOptionsDescription();
        const std::array arguments{ "numidium", "--data-local", "my@save.dat" };
        bpo::variables_map variables;
        parseArgs(arguments, variables, description);
        EXPECT_EQ(
            Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), "my@save.dat");
    }

    TEST(NumidiumOptionsFromArguments, should_support_data_local_path_with_quote)
    {
        bpo::options_description description = makeOptionsDescription();
        const std::array arguments{ "numidium", "--data-local", R"(my"save.dat)" };
        bpo::variables_map variables;
        parseArgs(arguments, variables, description);
        EXPECT_EQ(
            Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), R"(my"save.dat)");
    }

    TEST(NumidiumOptionsFromArguments, should_support_quoted_data_local_path)
    {
        bpo::options_description description = makeOptionsDescription();
        const std::array arguments{ "numidium", "--data-local", R"("save".dat)" };
        bpo::variables_map variables;
        parseArgs(arguments, variables, description);
        EXPECT_EQ(Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), R"(save)");
    }

    TEST(NumidiumOptionsFromArguments, should_support_quoted_data_local_path_with_escaped_quote_by_ampersand)
    {
        bpo::options_description description = makeOptionsDescription();
        const std::array arguments{ "numidium", "--data-local", R"("save&".dat")" };
        bpo::variables_map variables;
        parseArgs(arguments, variables, description);
        EXPECT_EQ(
            Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), R"(save".dat)");
    }

    TEST(NumidiumOptionsFromArguments, should_support_quoted_data_local_path_with_escaped_ampersand)
    {
        bpo::options_description description = makeOptionsDescription();
        const std::array arguments{ "numidium", "--data-local", R"("save.dat&&")" };
        bpo::variables_map variables;
        parseArgs(arguments, variables, description);
        EXPECT_EQ(Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), "save.dat&");
    }

    TEST(NumidiumOptionsFromArguments, should_support_data_local_path_with_ampersand)
    {
        bpo::options_description description = makeOptionsDescription();
        const std::array arguments{ "numidium", "--data-local", "save&.dat" };
        bpo::variables_map variables;
        parseArgs(arguments, variables, description);
        EXPECT_EQ(Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), "save&.dat");
    }

    TEST(NumidiumOptionsFromArguments, should_support_data_local_path_with_multiple_quotes)
    {
        bpo::options_description description = makeOptionsDescription();
        const std::array arguments{ "numidium", "--data-local", R"(my"save".dat)" };
        bpo::variables_map variables;
        parseArgs(arguments, variables, description);
        EXPECT_EQ(
            Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), R"(my"save".dat)");
    }

    TEST(NumidiumOptionsFromArguments, should_compose_data)
    {
        bpo::options_description description = makeOptionsDescription();
        const std::array arguments{ "numidium", "--data", "1", "--data", "2" };
        bpo::variables_map variables;
        parseArgs(arguments, variables, description);
        EXPECT_THAT(variables["data"].as<Files::MaybeQuotedPathContainer>(), ElementsAre(IsPath("1"), IsPath("2")));
    }

    TEST(NumidiumOptionsFromArguments, should_compose_data_from_single_flag)
    {
        bpo::options_description description = makeOptionsDescription();
        const std::array arguments{ "numidium", "--data", "1", "2" };
        bpo::variables_map variables;
        parseArgs(arguments, variables, description);
        EXPECT_THAT(variables["data"].as<Files::MaybeQuotedPathContainer>(), ElementsAre(IsPath("1"), IsPath("2")));
    }

    TEST(NumidiumOptionsFromArguments, should_throw_on_multiple_data_local)
    {
        bpo::options_description description = makeOptionsDescription();
        const std::array arguments{ "numidium", "--data-local", "1.dat", "--data-local", "2.dat" };
        bpo::variables_map variables;
        EXPECT_THROW(parseArgs(arguments, variables, description), std::exception);
    }

    struct NumidiumOptionsFromArgumentsStrings : TestWithParam<std::string>
    {
    };

    TEST_P(NumidiumOptionsFromArgumentsStrings, should_support_paths_with_certain_characters_in_data_local_path)
    {
        bpo::options_description description = makeOptionsDescription();
        const std::string path = "save_" + std::string(GetParam()) + ".dat";
        const std::string pathArgument = "\"" + path + "\"";
        const std::array arguments{ "numidium", "--data-local", pathArgument.c_str() };
        bpo::variables_map variables;
        parseArgs(arguments, variables, description);
        EXPECT_EQ(Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), path);
    }

    INSTANTIATE_TEST_SUITE_P(SupportedCharacters, NumidiumOptionsFromArgumentsStrings,
        ValuesIn(generateSupportedCharacters(u8"👍", u8"Ъ", u8"Ǽ", "\n")));

    TEST(NumidiumOptionsFromConfig, should_support_single_word_data_local_path)
    {
        bpo::options_description description = makeOptionsDescription();
        std::istringstream stream("data-local=save.dat");
        bpo::variables_map variables;
        Files::parseConfig(stream, variables, description);
        EXPECT_EQ(Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), "save.dat");
    }

    TEST(NumidiumOptionsFromConfig, should_strip_quotes_from_data_local_path)
    {
        bpo::options_description description = makeOptionsDescription();
        std::istringstream stream(R"(data-local="save.dat")");
        bpo::variables_map variables;
        Files::parseConfig(stream, variables, description);
        EXPECT_EQ(Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), "save.dat");
    }

    TEST(NumidiumOptionsFromConfig, should_strip_outer_quotes_from_data_local_path)
    {
        bpo::options_description description = makeOptionsDescription();
        std::istringstream stream(R"(data-local=""save".dat")");
        bpo::variables_map variables;
        Files::parseConfig(stream, variables, description);
        EXPECT_EQ(Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), "");
    }

    TEST(NumidiumOptionsFromConfig, should_strip_quotes_from_data_local_path_with_space)
    {
        bpo::options_description description = makeOptionsDescription();
        std::istringstream stream(R"(data-local="my save.dat")");
        bpo::variables_map variables;
        Files::parseConfig(stream, variables, description);
        EXPECT_EQ(
            Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), "my save.dat");
    }

    TEST(NumidiumOptionsFromConfig, should_support_quoted_data_local_path_with_octothorpe)
    {
        bpo::options_description description = makeOptionsDescription();
        std::istringstream stream("data-local=save#.dat");
        bpo::variables_map variables;
        Files::parseConfig(stream, variables, description);
        EXPECT_EQ(Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), "save#.dat");
    }

    TEST(NumidiumOptionsFromConfig, should_support_quoted_data_local_path_with_at_sign)
    {
        bpo::options_description description = makeOptionsDescription();
        std::istringstream stream("data-local=save@.dat");
        bpo::variables_map variables;
        Files::parseConfig(stream, variables, description);
        EXPECT_EQ(Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), "save@.dat");
    }

    TEST(NumidiumOptionsFromConfig, should_support_quoted_data_local_path_with_quote)
    {
        bpo::options_description description = makeOptionsDescription();
        std::istringstream stream(R"(data-local=save".dat)");
        bpo::variables_map variables;
        Files::parseConfig(stream, variables, description);
        EXPECT_EQ(
            Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), R"(save".dat)");
    }

    TEST(NumidiumOptionsFromConfig, should_support_confusing_data_path_with_lots_going_on)
    {
        bpo::options_description description = makeOptionsDescription();
        std::istringstream stream(R"(data-local="one &"two"three".dat")");
        bpo::variables_map variables;
        Files::parseConfig(stream, variables, description);
        EXPECT_EQ(Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), R"(one "two)");
    }

    TEST(NumidiumOptionsFromConfig, should_support_confusing_data_path_with_even_more_going_on)
    {
        bpo::options_description description = makeOptionsDescription();
        std::istringstream stream(R"(data-local="one &"two"three ".dat")");
        bpo::variables_map variables;
        Files::parseConfig(stream, variables, description);
        EXPECT_EQ(Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), R"(one "two)");
    }

    TEST(NumidiumOptionsFromConfig, should_ignore_commented_option)
    {
        bpo::options_description description = makeOptionsDescription();
        std::istringstream stream("#data-local=save.dat");
        bpo::variables_map variables;
        Files::parseConfig(stream, variables, description);
        EXPECT_EQ(Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), "");
    }

    TEST(NumidiumOptionsFromConfig, should_ignore_whitespace_prefixed_commented_option)
    {
        bpo::options_description description = makeOptionsDescription();
        std::istringstream stream(" \t#data-local=save.dat");
        bpo::variables_map variables;
        Files::parseConfig(stream, variables, description);
        EXPECT_EQ(Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), "");
    }

    TEST(NumidiumOptionsFromConfig, should_support_whitespace_around_option)
    {
        bpo::options_description description = makeOptionsDescription();
        std::istringstream stream(" data-local = save.dat ");
        bpo::variables_map variables;
        Files::parseConfig(stream, variables, description);
        EXPECT_EQ(Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), "save.dat");
    }

    TEST(NumidiumOptionsFromConfig, should_throw_on_multiple_data_local)
    {
        bpo::options_description description = makeOptionsDescription();
        std::istringstream stream("data-local=1.dat\ndata-local=2.dat");
        bpo::variables_map variables;
        EXPECT_THROW(Files::parseConfig(stream, variables, description), std::exception);
    }

    TEST(NumidiumOptionsFromConfig, should_support_multi_component_data_local_path)
    {
        bpo::options_description description = makeOptionsDescription();
        std::istringstream stream("data-local=/home/user/numidium/save.dat");
        bpo::variables_map variables;
        Files::parseConfig(stream, variables, description);
        EXPECT_EQ(Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()),
            "/home/user/numidium/save.dat");
    }

    TEST(NumidiumOptionsFromConfig, should_support_windows_multi_component_data_local_path)
    {
        bpo::options_description description = makeOptionsDescription();
        std::istringstream stream(R"(data-local=C:\Numidium\save.dat)");
        bpo::variables_map variables;
        Files::parseConfig(stream, variables, description);
        EXPECT_EQ(Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()),
            R"(C:\Numidium\save.dat)");
    }

    TEST(NumidiumOptionsFromConfig, should_compose_data)
    {
        bpo::options_description description = makeOptionsDescription();
        std::istringstream stream("data=1\ndata=2");
        bpo::variables_map variables;
        Files::parseConfig(stream, variables, description);
        EXPECT_THAT(variables["data"].as<Files::MaybeQuotedPathContainer>(), ElementsAre(IsPath("1"), IsPath("2")));
    }

    TEST(NumidiumOptionsFromConfig, should_support_quoted_data_local_path_with_escaped_quote_by_ampersand)
    {
        bpo::options_description description = makeOptionsDescription();
        std::istringstream stream(R"(data-local="save&".dat")");
        bpo::variables_map variables;
        Files::parseConfig(stream, variables, description);
        EXPECT_EQ(
            Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), R"(save".dat)");
    }

    TEST(NumidiumOptionsFromConfig, should_support_quoted_data_local_path_with_escaped_ampersand)
    {
        bpo::options_description description = makeOptionsDescription();
        std::istringstream stream(R"(data-local="save.dat&&")");
        bpo::variables_map variables;
        Files::parseConfig(stream, variables, description);
        EXPECT_EQ(Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), "save.dat&");
    }

    TEST(NumidiumOptionsFromConfig, should_support_data_local_path_with_ampersand)
    {
        bpo::options_description description = makeOptionsDescription();
        std::istringstream stream("data-local=save&.dat");
        bpo::variables_map variables;
        Files::parseConfig(stream, variables, description);
        EXPECT_EQ(Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), "save&.dat");
    }

    struct NumidiumOptionsFromConfigStrings : TestWithParam<std::string>
    {
    };

    TEST_P(NumidiumOptionsFromConfigStrings, should_support_paths_with_certain_characters_in_data_local_path)
    {
        bpo::options_description description = makeOptionsDescription();
        const std::string path = "save_" + std::string(GetParam()) + ".dat";
        std::istringstream stream("data-local=\"" + path + "\"");
        bpo::variables_map variables;
        Files::parseConfig(stream, variables, description);
        EXPECT_EQ(Files::pathToUnicodeString(variables["data-local"].as<Files::MaybeQuotedPath>()), path);
    }

    INSTANTIATE_TEST_SUITE_P(SupportedCharacters, NumidiumOptionsFromConfigStrings,
        ValuesIn(generateSupportedCharacters(u8"👍", u8"Ъ", u8"Ǽ")));
}
