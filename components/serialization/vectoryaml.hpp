#ifndef NUMIDIUM_COMPONENTS_SERIALIZATION_VECTORYAML_H
#define NUMIDIUM_COMPONENTS_SERIALIZATION_VECTORYAML_H

#include <components/misc/vector.hpp>
#include <yaml-cpp/yaml.h>

namespace Serialization
{
    template <class VectorType>
    YAML::Node encodeVector(const VectorType& rhs)
    {
        YAML::Node node;
        for (int i = 0; i < VectorType::num_components; ++i)
            node.push_back(rhs[i]);

        return node;
    }

    template <class VectorType>
    bool decodeVector(const YAML::Node& node, VectorType& rhs)
    {
        if (!node.IsSequence() || node.size() != VectorType::num_components)
            return false;

        for (int i = 0; i < VectorType::num_components; ++i)
            rhs[i] = node[i].as<typename VectorType::value_type>();

        return true;
    }
}

namespace YAML
{

    template <>
    struct convert<Misc::Vec2f>
    {
        static Node encode(const Misc::Vec2f& rhs) { return Serialization::encodeVector(rhs); }

        static bool decode(const Node& node, Misc::Vec2f& rhs) { return Serialization::decodeVector(node, rhs); }
    };

    template <>
    struct convert<Misc::Vec3f>
    {
        static Node encode(const Misc::Vec3f& rhs) { return Serialization::encodeVector(rhs); }

        static bool decode(const Node& node, Misc::Vec3f& rhs) { return Serialization::decodeVector(node, rhs); }
    };

    template <>
    struct convert<Misc::Vec4f>
    {
        static Node encode(const Misc::Vec4f& rhs) { return Serialization::encodeVector(rhs); }

        static bool decode(const Node& node, Misc::Vec4f& rhs) { return Serialization::decodeVector(node, rhs); }
    };

}

#endif