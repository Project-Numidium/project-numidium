#ifndef NUMIDIUM_LUAU_SPEC_EXPORTER_HPP
#define NUMIDIUM_LUAU_SPEC_EXPORTER_HPP

#include <map>
#include <string>
#include <string_view>
#include <vector>

#include <Luau/Ast.h>
#include <Luau/JsonEmitter.h>

namespace LuaSpec
{
    class Exporter
    {
    public:
        explicit Exporter(std::string_view source);
        std::string generate(const Luau::AstStatBlock& root);

    private:
        using Object = Luau::Json::ObjectEmitter;
        using Array = Luau::Json::ArrayEmitter;

        struct Member
        {
            std::string_view mName;
            Luau::AstType* mType;
            Luau::Location mLocation;
            Luau::AstTableAccess mAccess;
            bool mMethod;
        };

        struct Documentation
        {
            std::string mDescription;
            std::map<std::string_view, std::string> mParameters;
            std::string mReturns;
        };

        Documentation readDocumentation(const Luau::Location& location) const;
        void declaration(Object& out, const Luau::AstStat& statement, const Documentation& docs);
        void members(const std::vector<Member>& entries);
        void sourceInfo(Object& out, const Luau::Location& location, const Documentation& docs);
        void type(Object& out, const Luau::AstNode& node);
        void typeField(std::string_view key, const Luau::AstNode& node);
        void table(const Luau::AstTypeTable& node);
        void indexer(const Luau::AstTableIndexer& index);
        void signature(Object& out, const Luau::AstTypeFunction& function, bool skipSelf, const Documentation& docs);
        void generics(Luau::AstArray<Luau::AstGenericType*> types, Luau::AstArray<Luau::AstGenericTypePack*> packs);
        void parameters(Luau::AstArray<Luau::AstTypeOrPack> arguments);
        void returns(const Luau::AstTypePack& pack);
        void access(Object& out, Luau::AstTableAccess mode);

        Object object(std::string_view key);
        Array array(std::string_view key);
        Object element();
        void key(std::string_view name);

        Luau::Json::JsonEmitter mJson;
        std::vector<std::string_view> mLines;
        std::string_view mFile;
        unsigned int mFirstLine = 0;
    };
}

#endif
