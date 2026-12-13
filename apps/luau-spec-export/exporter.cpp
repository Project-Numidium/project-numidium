#include "exporter.hpp"

#include <stdexcept>

namespace LuaSpec
{
    using namespace Luau;

    namespace
    {
        constexpr std::string_view interfacesPath = "src/interfaces/";

        std::string_view category(std::string_view file, std::string_view name)
        {
            if (file.starts_with(interfacesPath))
                return "Interface";
            const auto directory = file.substr(0, file.rfind('/'));
            if (directory == "src/globals")
                return "Global";
            if (directory == "src/libraries")
                return "Library";
            if (directory == "src/enums")
                return "Enum";
            if (directory == "src/datatypes")
                return "DataType";
            if (directory == "src/classes")
                return "Class";
            if (directory == "src/classes/services")
                return "Service";
            if (directory == "src" && (name.ends_with("UI") || file == "src/" + std::string(name) + ".d.luau"))
                return "Namespace";
            throw std::runtime_error("Cannot classify " + std::string(name) + " in "
                + (file.empty() ? "input without a -- src/...d.luau marker" : std::string(file)));
        }

        bool hasSelf(const AstTypeFunction& function)
        {
            return function.argNames.size && function.argNames.data[0] && function.argNames.data[0]->first == "self";
        }

        bool isComment(std::string_view line)
        {
            const auto start = line.find_first_not_of(" \t");
            return start != std::string_view::npos && line.substr(start).starts_with("--");
        }

        std::string_view takeWord(std::string_view& text)
        {
            const auto start = text.find_first_not_of(" \t");
            if (start == std::string_view::npos)
                return {};
            const auto end = text.find_first_of(" \t", start);
            const auto word = text.substr(start, end - start);
            const auto next = text.find_first_not_of(" \t", end);
            text = next == std::string_view::npos ? std::string_view{} : text.substr(next);
            return word;
        }

        std::vector<std::string_view> enumItems(const AstStatDeclareExternType& declaration)
        {
            std::vector<std::string_view> names;
            for (const auto& field : declaration.props)
            {
                if (field.name != "Name")
                    continue;
                const auto* options = field.ty->as<AstTypeUnion>();
                if (options)
                {
                    for (const auto* option : options->types)
                        if (const auto* literal = option->as<AstTypeSingletonString>())
                            names.emplace_back(literal->value.data, literal->value.size);
                }
                else if (const auto* literal = field.ty->as<AstTypeSingletonString>())
                    names.emplace_back(literal->value.data, literal->value.size);
            }
            return names;
        }

        const AstTypeFunction* asFunction(const AstType& type)
        {
            if (const auto* group = type.as<AstTypeGroup>())
                return group->type->as<AstTypeFunction>();
            return type.as<AstTypeFunction>();
        }

        const AstTypeFunction* firstSignature(const AstType& type)
        {
            const auto* intersection = type.as<AstTypeIntersection>();
            if (!intersection)
                return asFunction(type);

            for (const auto* part : intersection->types)
                if (!asFunction(*part))
                    return nullptr;
            return asFunction(*intersection->types.data[0]);
        }

        std::string_view group(const AstType& type, bool method)
        {
            if (const auto* fn = firstSignature(type))
                return method || hasSelf(*fn) ? "methods" : "functions";
            if (const auto* ref = type.as<AstTypeReference>(); ref && ref->name == "Signal")
                return "events";
            return "properties";
        }
    }

    Exporter::Exporter(std::string_view source)
    {
        while (!source.empty())
        {
            const auto end = source.find('\n');
            auto line = source.substr(0, end);
            if (line.ends_with('\r'))
                line.remove_suffix(1);
            mLines.push_back(line);
            if (end == std::string_view::npos)
                break;
            source.remove_prefix(end + 1);
        }
    }

    std::string Exporter::generate(const AstStatBlock& root)
    {
        if (!root.body.size)
            throw std::runtime_error("No declarations found");

        auto document = mJson.writeObject();
        document.writePair("schemaVersion", 1);
        {
            auto declarations = array("declarations");
            unsigned int line = 0;
            for (const auto* statement : root.body)
            {
                // The bundler marks the first line of each source fragment.
                for (; line < statement->location.begin.line; ++line)
                {
                    if (mLines[line].starts_with("-- src/") && mLines[line].ends_with(".d.luau"))
                    {
                        mFile = mLines[line].substr(3);
                        mFirstLine = line + 1;
                    }
                }
                auto entry = element();
                const auto docs = readDocumentation(statement->location);
                declaration(entry, *statement, docs);
                if (mFile.starts_with(interfacesPath))
                {
                    const auto path = mFile.substr(interfacesPath.size());
                    const auto slash = path.find('/');
                    if (slash != std::string_view::npos)
                        entry.writePair("interfaceGroup", path.substr(0, slash));
                }
                sourceInfo(entry, statement->location, docs);
            }
        }
        document.finish();
        return mJson.str();
    }

    void Exporter::declaration(Object& out, const AstStat& statement, const Documentation& docs)
    {
        std::vector<Member> entries;
        const AstTableIndexer* tableIndex = nullptr;
        if (const auto* external = statement.as<AstStatDeclareExternType>())
        {
            out.writePair("name", external->name.value);
            const auto kind = category(mFile, external->name.value);
            out.writePair("kind", kind);
            if (kind == "Enum")
            {
                auto items = array("items");
                for (const auto name : enumItems(*external))
                    items.writeValue(name);
            }
            if (external->superName)
                out.writePair("extends", external->superName->value);
            for (const auto& prop : external->props)
                entries.push_back({ prop.name.value, prop.ty, prop.location, prop.access, prop.isMethod });
            tableIndex = external->indexer;
        }
        else
        {
            const AstType* value = nullptr;
            if (const auto* alias = statement.as<AstStatTypeAlias>())
            {
                out.writePair("name", alias->name.value);
                out.writePair("kind", category(mFile, alias->name.value));
                out.writePair("exported", alias->exported);
                generics(alias->generics, alias->genericPacks);
                value = alias->type;
            }
            else if (const auto* global = statement.as<AstStatDeclareGlobal>())
            {
                out.writePair("name", global->name.value);
                out.writePair("kind", category(mFile, global->name.value));
                value = global->type;
            }
            else
                throw std::runtime_error(
                    "Unsupported statement at line " + std::to_string(statement.location.begin.line + 1));

            if (const auto* fn = asFunction(*value))
            {
                auto field = object("type");
                field.writePair("kind", "Function");
                signature(field, *fn, false, docs);
                return;
            }
            const auto* record = value->as<AstTypeTable>();
            if (!record || (record->indexer && !record->props.size))
            {
                typeField("type", *value);
                return;
            }
            for (const auto& prop : record->props)
                entries.push_back({ prop.name.value, prop.type, prop.location, prop.access, false });
            tableIndex = record->indexer;
        }

        members(entries);
        if (tableIndex)
            indexer(*tableIndex);
    }

    void Exporter::members(const std::vector<Member>& entries)
    {
        for (std::string_view section : { "properties", "methods", "functions", "events" })
        {
            auto list = array(section);
            for (const Member& member : entries)
            {
                if (group(*member.mType, member.mMethod) != section)
                    continue;

                auto item = element();
                item.writePair("name", member.mName);
                const auto docs = readDocumentation(member.mLocation);
                sourceInfo(item, member.mLocation, docs);
                if (const auto* fn = firstSignature(*member.mType))
                {
                    // Luau already removes self from extern methods, but table signatures retain it.
                    signature(item, *fn, !member.mMethod && hasSelf(*fn), docs);
                    if (const auto* intersection = member.mType->as<AstTypeIntersection>())
                    {
                        auto overloads = array("overloads");
                        for (size_t i = 1; i < intersection->types.size; ++i)
                        {
                            auto overload = element();
                            const auto* other = asFunction(*intersection->types.data[i]);
                            signature(overload, *other, !member.mMethod && hasSelf(*other), docs);
                        }
                    }
                }
                else
                {
                    access(item, member.mAccess);
                    typeField("type", *member.mType);
                }
            }
        }
    }

    void Exporter::sourceInfo(Object& out, const Location& location, const Documentation& docs)
    {
        const auto line = location.begin.line;
        {
            auto source = object("source");
            if (!mFile.empty())
                source.writePair("file", mFile);
            source.writePair("line", line - mFirstLine + 1);
        }

        if (!docs.mDescription.empty())
            out.writePair("description", docs.mDescription);
    }

    Exporter::Documentation Exporter::readDocumentation(const Location& location) const
    {
        const auto line = location.begin.line;
        auto start = line;
        while (start > mFirstLine && isComment(mLines[start - 1]))
            --start;
        Documentation docs;
        auto* current = &docs.mDescription;
        for (auto i = start; i < line; ++i)
        {
            auto comment = mLines[i].substr(mLines[i].find("--") + 2);
            if (comment.starts_with('-'))
                comment.remove_prefix(1);
            if (comment.starts_with(' '))
                comment.remove_prefix(1);
            // A tag starts a new field. Following comment lines continue that field.
            auto text = comment;
            const auto tag = takeWord(text);
            if (tag == "@param")
            {
                const auto name = takeWord(text);
                if (name.empty())
                    continue;
                current = &docs.mParameters[name];
                comment = text;
            }
            else if (tag == "@return")
            {
                current = &docs.mReturns;
                comment = text;
            }
            if (!current->empty())
                *current += '\n';
            *current += comment;
        }
        return docs;
    }

    void Exporter::key(std::string_view name)
    {
        mJson.writeComma();
        Json::write(mJson, name);
        mJson.writeRaw(':');
    }

    Exporter::Object Exporter::object(std::string_view name)
    {
        key(name);
        return mJson.writeObject();
    }

    Exporter::Array Exporter::array(std::string_view name)
    {
        key(name);
        return mJson.writeArray();
    }

    Exporter::Object Exporter::element()
    {
        mJson.writeComma();
        return mJson.writeObject();
    }
}
