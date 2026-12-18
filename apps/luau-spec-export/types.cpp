#include "exporter.hpp"

#include <stdexcept>

namespace LuaSpec
{
    using namespace Luau;

    namespace
    {
        bool isPrimitive(std::string_view name)
        {
            return name == "nil" || name == "boolean" || name == "number" || name == "string" || name == "thread"
                || name == "buffer" || name == "any" || name == "unknown" || name == "never";
        }

        bool isArray(const AstTypeTable& table)
        {
            // For { T } the parser synthesizes a number index with an empty source range.
            if (table.props.size || !table.indexer)
                return false;
            const auto& location = table.indexer->indexType->location;
            return location.begin == location.end;
        }
    }

    void Exporter::typeField(std::string_view name, const AstNode& node)
    {
        auto field = object(name);
        type(field, node);
    }

    void Exporter::type(Object& out, const AstNode& node)
    {
        if (const auto* ref = node.as<AstTypeReference>())
        {
            out.writePair("kind", isPrimitive(ref->name.value) ? "Primitive" : "Reference");
            out.writePair("name", ref->name.value);
            if (ref->prefix)
                out.writePair("prefix", ref->prefix->value);
            if (ref->hasParameterList)
                parameters(ref->parameters);
        }
        else if (node.is<AstTypeTypeof>())
        {
            // Keep the expression as written. Resolving its type would require the Luau type checker.
            const auto& [begin, end] = node.location;
            std::string expression;
            for (auto line = begin.line; line <= end.line; ++line)
            {
                auto part = mLines.at(line);
                if (line == end.line)
                    part = part.substr(0, end.column);
                if (line == begin.line)
                    part.remove_prefix(begin.column);
                if (line != begin.line)
                    expression += ' ';
                expression += part;
            }
            out.writePair("kind", "Reference");
            out.writePair("name", expression);
        }
        else if (const auto* record = node.as<AstTypeTable>())
        {
            if (isArray(*record))
            {
                out.writePair("kind", "Array");
                typeField("element", *record->indexer->resultType);
            }
            else
            {
                out.writePair("kind", "Table");
                table(*record);
            }
        }
        else if (const auto* fn = node.as<AstTypeFunction>())
        {
            out.writePair("kind", "Function");
            signature(out, *fn, false, {});
        }
        else if (const auto* grouped = node.as<AstTypeGroup>())
            type(out, *grouped->type);
        else if (const auto* alternatives = node.as<AstTypeUnion>())
        {
            const auto& parts = alternatives->types;
            if (parts.size == 2 && parts.data[1]->is<AstTypeOptional>())
            {
                out.writePair("kind", "Optional");
                typeField("value", *parts.data[0]);
                return;
            }
            out.writePair("kind", "Union");
            auto list = array("types");
            for (const auto* part : parts)
            {
                auto item = element();
                type(item, *part);
            }
        }
        else if (const auto* intersection = node.as<AstTypeIntersection>())
        {
            out.writePair("kind", "Intersection");
            auto list = array("types");
            for (const auto* part : intersection->types)
            {
                auto item = element();
                type(item, *part);
            }
        }
        else if (node.is<AstTypeOptional>())
        {
            out.writePair("kind", "Primitive");
            out.writePair("name", "nil");
        }
        else if (const auto* literal = node.as<AstTypeSingletonString>())
        {
            out.writePair("kind", "Literal");
            out.writePair("value", std::string_view(literal->value.data, literal->value.size));
        }
        else if (const auto* boolean = node.as<AstTypeSingletonBool>())
        {
            out.writePair("kind", "Literal");
            out.writePair("value", boolean->value);
        }
        else if (const auto* generic = node.as<AstTypePackGeneric>())
        {
            out.writePair("kind", "GenericPack");
            out.writePair("name", generic->genericName.value);
        }
        else if (const auto* variadic = node.as<AstTypePackVariadic>())
        {
            out.writePair("kind", "Variadic");
            typeField("element", *variadic->variadicType);
        }
        else if (const auto* pack = node.as<AstTypePackExplicit>())
        {
            out.writePair("kind", "Pack");
            returns(*pack);
        }
        else
            throw std::runtime_error("Unsupported type at line " + std::to_string(node.location.begin.line + 1));
    }

    void Exporter::table(const AstTypeTable& node)
    {
        {
            auto fields = array("fields");
            for (const auto& prop : node.props)
            {
                auto field = element();
                field.writePair("name", prop.name.value);
                access(field, prop.access);
                typeField("type", *prop.type);
            }
        }
        if (node.indexer)
            indexer(*node.indexer);
    }

    void Exporter::indexer(const AstTableIndexer& index)
    {
        auto entry = object("indexer");
        access(entry, index.access);
        typeField("key", *index.indexType);
        typeField("value", *index.resultType);
    }

    void Exporter::access(Object& out, AstTableAccess mode)
    {
        if (mode == AstTableAccess::Read)
            out.writePair("readOnly", true);
        if (mode == AstTableAccess::Write)
            out.writePair("writeOnly", true);
    }

    void Exporter::generics(AstArray<AstGenericType*> types, AstArray<AstGenericTypePack*> packs)
    {
        if (!types.size && !packs.size)
            return;
        auto list = array("generics");
        for (const auto* param : types)
        {
            auto item = element();
            item.writePair("name", param->name.value);
            if (param->defaultValue)
                typeField("default", *param->defaultValue);
        }
        for (const auto* pack : packs)
        {
            auto item = element();
            item.writePair("name", pack->name.value);
            item.writePair("pack", true);
            if (pack->defaultValue)
                typeField("default", *pack->defaultValue);
        }
    }

    void Exporter::parameters(AstArray<AstTypeOrPack> arguments)
    {
        auto list = array("arguments");
        for (const auto& argument : arguments)
        {
            auto item = element();
            if (argument.type)
                type(item, *argument.type);
            else
                type(item, *argument.typePack);
        }
    }

    void Exporter::signature(Object& out, const AstTypeFunction& function, bool skipSelf, const Documentation& docs)
    {
        if (!docs.mReturns.empty())
            out.writePair("returnDescription", docs.mReturns);
        generics(function.generics, function.genericPacks);
        {
            auto list = array("parameters");
            const auto& names = function.argNames;
            const auto& types = function.argTypes;
            for (std::size_t i = skipSelf ? 1 : 0; i < types.types.size; ++i)
            {
                auto parameter = element();
                if (i < names.size && names.data[i])
                {
                    const std::string_view name = names.data[i]->first.value;
                    parameter.writePair("name", name);
                    if (const auto it = docs.mParameters.find(name); it != docs.mParameters.end())
                        parameter.writePair("description", it->second);
                }
                typeField("type", *types.types.data[i]);
            }
            if (types.tailType)
            {
                auto parameter = element();
                if (const auto it = docs.mParameters.find("..."); it != docs.mParameters.end())
                    parameter.writePair("description", it->second);
                typeField("type", *types.tailType);
            }
        }
        returns(*function.returnTypes);
    }

    void Exporter::returns(const AstTypePack& pack)
    {
        auto list = array("returns");
        if (const auto* values = pack.as<AstTypePackExplicit>())
        {
            for (const auto* result : values->typeList.types)
            {
                auto entry = element();
                type(entry, *result);
            }
            if (!values->typeList.tailType)
                return;
            auto tail = element();
            type(tail, *values->typeList.tailType);
        }
        else
        {
            auto result = element();
            type(result, pack);
        }
    }
}
