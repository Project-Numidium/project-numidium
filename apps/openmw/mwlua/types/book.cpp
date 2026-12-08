#include "types.hpp"

#include "nativerecord.hpp"

#include <components/esm3/loadbook.hpp>
#include <components/esm3/loadskil.hpp>
#include <components/lua/luastate.hpp>
#include <components/lua/util.hpp>
#include <components/misc/finitevalues.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/misc/strings/lower.hpp>

namespace MWLua
{
    namespace
    {
        template <bool Writable>
        void addUserType(lua_State* lua)
        {
            Types::RecordFields<ESM::Book, Writable> record(lua, "ESM3_Book");
            record.idProperty(false);

            record.template field<&ESM::Book::mName>("name");
            record.model();
            record.template field<&ESM::Book::mScript>("mwscript");
            record.icon();
            record.template field<&ESM::Book::mText>("text");
            record.template field<&ESM::Book::mEnchant>("enchant");
            record.template field<&ESM::Book::mData, &ESM::Book::BKDTstruct::mValue>("value");
            record.template field<&ESM::Book::mData, &ESM::Book::BKDTstruct::mWeight>("weight");
            record.template field<&ESM::Book::mData, &ESM::Book::BKDTstruct::mSkillId>("skill");

            record.template property<[](const ESM::Book& value) { return value.mData.mIsScroll != 0; },
                [](ESM::Book& value, lua_State* state, int index) {
                    value.mData.mIsScroll = Types::readField<bool>(state, index);
                }>("isScroll");
            record.template property<[](const ESM::Book& value) { return value.mData.mEnchant * 0.1f; },
                [](ESM::Book& value, lua_State* state, int index) {
                    value.mData.mEnchant
                        = static_cast<int32_t>(std::round(Types::readFinite<float>(state, index) * 10));
                }>("enchantCapacity");
            record.finish();
        }
    }

    // Populates a book struct from a Lua table.
    ESM::Book tableToBook(lua_State* lua, int index)
    {
        const Types::DraftTable rec(lua, index);
        auto book = rec.fromTemplate<ESM::Book>();
        rec.assign("name", book.mName);
        rec.model(book.mModel);
        rec.assign("icon", book.mIcon);
        rec.assign("text", book.mText);
        rec.assign("enchant", book.mEnchant);

        rec.withField("enchantCapacity", [&](lua_State* state, int value) {
            book.mData.mEnchant = static_cast<int32_t>(std::round(Types::readFinite<float>(state, value) * 10));
        });
        rec.assign("mwscript", book.mScript);
        rec.assign("weight", book.mData.mWeight);
        rec.assign("value", book.mData.mValue);
        if (const auto value = rec.get<bool>("isScroll"))
            book.mData.mIsScroll = *value ? 1 : 0;

        rec.assign("skill", book.mData.mSkillId);

        return book;
    }

    void addMutableBookType(lua_State* lua)
    {
        addUserType<true>(lua);
    }

    void addBookBindings(lua_State* lua, const Context&)
    {
        Types::addDraftFunction<tableToBook>(lua);

        addRecordFunctionBinding<ESM::Book>(lua);
        addUserType<false>(lua);
    }
}