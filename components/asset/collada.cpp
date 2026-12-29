#include "collada.hpp"

#include <components/files/hash.hpp>
#include <components/files/utils.hpp>

#include <assimp/IOSystem.hpp>
#include <assimp/Importer.hpp>
#include <assimp/config.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <pugixml.hpp>

#include <sstream>
#include <stdexcept>

namespace Asset
{
    namespace
    {
        // Only the supplied VFS stream may be read. Texture references are resolved by the image manager.
        class NoExternalFiles final : public Assimp::IOSystem
        {
        public:
            bool Exists(const char*) const override { return false; }
            char getOsSeparator() const override { return '/'; }
            Assimp::IOStream* Open(const char*, const char*) override { return nullptr; }
            void Close(Assimp::IOStream*) override {}
        };

        void descriptions(pugi::xml_node node, Collada& result, unsigned depth)
        {
            if (depth > 256)
                throw std::runtime_error("Collada node hierarchy exceeds 256 levels");
            for (auto extra : node.children("extra"))
                for (auto technique : extra.children("technique"))
                    for (auto item : technique.child("Descriptions").children("Description"))
                    {
                        auto name = node.attribute("name");
                        if (!name)
                            name = node.attribute("id");
                        result.mDescriptions[name.value()].push_back(item.child_value());
                    }
            for (auto child : node.children("node"))
                descriptions(child, result, depth + 1);
        }
    }

    Collada readCollada(std::string_view name, std::istream& stream)
    {
        const auto size = Files::getStreamSizeLeft(stream);
        if (size <= 0 || size > (1 << 29))
            throw std::runtime_error("Invalid Collada file size");
        Collada result;
        const auto hash = Files::getHash(name, stream);
        result.mHash.assign(reinterpret_cast<const char*>(hash.data()), sizeof(hash));
        std::vector<char> bytes(static_cast<std::size_t>(size));
        if (!stream.read(bytes.data(), size))
            throw std::runtime_error("Truncated Collada file");

        // Assimp omits custom node metadata, including alpha tests and body part attachment hints.
        {
            pugi::xml_document document;
            if (!document.load_buffer(bytes.data(), bytes.size()))
                throw std::runtime_error("Invalid Collada XML");
            // Assimp multiplies each inverse bind by this optional matrix even when it was omitted.
            // Supply the Collada identity default before import, preserving explicitly authored matrices.
            bool changed = false;
            for (auto library : document.document_element().children("library_controllers"))
                for (auto controller : library.children("controller"))
                    if (auto skin = controller.child("skin"); skin && !skin.child("bind_shape_matrix"))
                    {
                        skin.prepend_child("bind_shape_matrix").text().set("1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1");
                        changed = true;
                    }
            if (changed)
            {
                std::ostringstream xml;
                document.save(xml, "", pugi::format_raw);
                const auto updated = xml.str();
                bytes.assign(updated.begin(), updated.end());
            }
            auto scenes = document.document_element().child("library_visual_scenes");
            for (auto scene : scenes.children("visual_scene"))
                descriptions(scene, result, 0);
        }

        Assimp::Importer importer;
        importer.SetIOHandler(new NoExternalFiles);
        importer.SetPropertyBool(AI_CONFIG_IMPORT_COLLADA_USE_COLLADA_NAMES, true);
        const auto* scene = importer.ReadFileFromMemory(bytes.data(), bytes.size(),
            aiProcess_Triangulate | aiProcess_SortByPType | aiProcess_GenSmoothNormals
                | aiProcess_ValidateDataStructure,
            "dae");
        if (!scene || !scene->mRootNode)
            throw std::runtime_error(std::string("Collada import failed: ") + importer.GetErrorString());
        // Assimp emits Y-up regardless of the document basis. Numidium is Z-up.
        auto* owned = importer.GetOrphanedScene();
        result.mScene.reset(owned);
        const aiMatrix4x4 toZUp(1, 0, 0, 0, 0, 0, -1, 0, 0, 1, 0, 0, 0, 0, 0, 1);
        owned->mRootNode->mTransformation = toZUp * owned->mRootNode->mTransformation;
        return result;
    }
}
