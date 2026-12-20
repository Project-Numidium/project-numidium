#pragma once

#include "runtime.hpp"
#include <components/interpreter/context.hpp>

namespace MWScriptServer
{
    struct Invocation final : Interpreter::Context
    {
        Invocation(Runtime& engine, const Script& program, const std::string& script,
            const ObjectPtr& player, const ObjectPtr& owner, bool activation);

        Runtime& mEngine;
        const Script& mProgram;
        const std::string& mScript;
        ObjectPtr mPlayer;
        ObjectPtr mOwner;
        ObjectPtr mTarget;
        ObjectPtr mActor;
        std::string mReference;
        std::string mPrefix;
        Attributes& mVariables;
        mutable std::optional<Attributes> mFactionNames;
        std::string_view factionName(std::string_view key) const;
        bool mActivation;
        bool mApply = false;
        bool mActivationChecked = false;

        std::string localKey(char type, int index) const;
        double global(std::string_view name) const;
        void setGlobal(std::string_view name, double value);
        double member(const ESM::RefId& id, std::string_view name, bool global) const;
        void setMember(const ESM::RefId& id, std::string_view name, bool global, double value);
        std::string_view profile(std::string_view name) const;
        ESM::RefId getTarget() const override;
        int getLocalShort(int index) const override;
        int getLocalLong(int index) const override;
        float getLocalFloat(int index) const override;
        void setLocalShort(int index, int value) override;
        void setLocalLong(int index, int value) override;
        void setLocalFloat(int index, float value) override;
        void messageBox(std::string_view message, const std::vector<std::string>& buttons) override;
        void report(const std::string& message) override;
        int getGlobalShort(std::string_view name) const override;
        int getGlobalLong(std::string_view name) const override;
        float getGlobalFloat(std::string_view name) const override;
        void setGlobalShort(std::string_view name, int value) override;
        void setGlobalLong(std::string_view name, int value) override;
        void setGlobalFloat(std::string_view name, float value) override;
        std::vector<std::string> getGlobals() const override;
        char getGlobalType(std::string_view name) const override;
        std::string getActionBinding(std::string_view action) const override;
        std::string_view getActorName() const override;
        std::string_view getNPCRace() const override;
        std::string_view getNPCClass() const override;
        std::string_view getNPCFaction() const override;
        std::string_view getNPCRank() const override;
        std::string_view getPCName() const override;
        std::string_view getPCRace() const override;
        std::string_view getPCClass() const override;
        std::string_view getPCRank() const override;
        std::string_view getPCNextRank() const override;
        int getPCBounty() const override;
        std::string_view getCurrentCellName() const override;
        int getMemberShort(ESM::RefId id, std::string_view name, bool global) const override;
        int getMemberLong(ESM::RefId id, std::string_view name, bool global) const override;
        float getMemberFloat(ESM::RefId id, std::string_view name, bool global) const override;
        void setMemberShort(ESM::RefId id, std::string_view name, int value, bool global) override;
        void setMemberLong(ESM::RefId id, std::string_view name, int value, bool global) override;
        void setMemberFloat(ESM::RefId id, std::string_view name, float value, bool global) override;
    };
}
