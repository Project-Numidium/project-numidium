#ifndef MWLUA_OBJECTVARIANT_H
#define MWLUA_OBJECTVARIANT_H

#include <variant>

#include "localscripts.hpp"
#include "object.hpp"

namespace MWLua
{

    class ObjectVariant
    {
    public:
        ObjectVariant(lua_State* lua, int index) { assign(lua, index); }

        bool isSelfObject() const { return std::holds_alternative<std::shared_ptr<SelfObject*>>(mVariant); }
        bool isLObject() const { return std::holds_alternative<LObject>(mVariant); }
        bool isGObject() const { return std::holds_alternative<GObject>(mVariant); }

        SelfObject* asSelfObject() const
        {
            if (!isSelfObject())
                throw std::runtime_error("Allowed only in local scripts for 'numidium.self'.");
            if (auto* self = *std::get<std::shared_ptr<SelfObject*>>(mVariant))
                return self;
            throw std::runtime_error("The object script is no longer available");
        }

        const MWWorld::Ptr& ptr() const
        {
            return std::visit(
                [this](const auto& variant) -> const MWWorld::Ptr& {
                    using T = std::decay_t<decltype(variant)>;
                    if constexpr (std::is_same_v<T, std::shared_ptr<SelfObject*>>)
                        return asSelfObject()->ptr();
                    else
                        return variant.ptr();
                },
                mVariant);
        }

        Object object() const { return Object(ptr()); }

    private:
        void assign(lua_State* lua, int index)
        {
            if (auto handle = readSelfHandle(lua, index))
                mVariant.emplace<std::shared_ptr<SelfObject*>>(std::move(handle));
            else if (const auto* local = readObjectOrCell<LObject>(lua, index))
                mVariant.emplace<LObject>(*local);
            else if (const auto* global = readObjectOrCell<GObject>(lua, index))
                mVariant.emplace<GObject>(*global);
            else
                throw std::runtime_error("Expected game object");
        }

        std::variant<std::shared_ptr<SelfObject*>, LObject, GObject> mVariant;
    };

} // namespace MWLua

#endif // MWLUA_OBJECTVARIANT_H
