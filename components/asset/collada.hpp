#ifndef NUMIDIUM_COMPONENTS_ASSET_COLLADA_HPP
#define NUMIDIUM_COMPONENTS_ASSET_COLLADA_HPP

#include <iosfwd>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

struct aiScene;

namespace Asset
{
    // Own the imported hierarchy independently of the input stream and any presentation objects.
    struct Collada
    {
        std::shared_ptr<const aiScene> mScene;
        std::string mHash;
        std::map<std::string, std::vector<std::string>, std::less<>> mDescriptions;
    };

    Collada readCollada(std::string_view name, std::istream& stream);
}

#endif
