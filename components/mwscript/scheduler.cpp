#include "context.hpp"
#include "classselection.hpp"

#include <components/debug/debuglog.hpp>
#include <components/luav2/inventory.hpp>
#include <components/misc/strings/algorithm.hpp>

#include <algorithm>
#include <array>

namespace MWScriptServer
{
    namespace
    {
        // Back can revisit several earlier steps. Resume up to the menu originally requested by MWScript.
        constexpr std::array<std::string_view, 4> characterMenus{ "Name", "Race", "Class", "BirthSign" };

        bool validAppearance(const Catalog& catalog, const std::vector<std::string>& fields)
        {
            if (fields.size() != 4 || (fields[1] != "Male" && fields[1] != "Female"))
                return false;
            const auto races = catalog.mOptions.find("Race");
            if (races == catalog.mOptions.end() || !races->second.contains(fields[0]))
                return false;

            const auto matches = [&](const Catalog::BodyPart& part, bool hair) {
                return part.mRace == fields[0] && part.mFemale == (fields[1] == "Female") && part.mHair == hair;
            };
            const auto head = catalog.mBodyParts.find(fields[2]);
            if (head == catalog.mBodyParts.end() || !matches(head->second, false))
                return false;
            if (fields[3].empty())
                return std::ranges::none_of(catalog.mBodyParts, [&](const auto& item) { return matches(item.second, true); });
            const auto hair = catalog.mBodyParts.find(fields[3]);
            return hair != catalog.mBodyParts.end() && matches(hair->second, true);
        }

        void applyProfile(LuaV2::World& world, const ObjectPtr& player, bool applyClass = true)
        {
            auto actor = world.find(player->mState.mActor);
            // Movement reads these base values directly from the player replica.
            if (const auto selected = actor->mMechanics.find("MWClass"); applyClass && selected != actor->mMechanics.end())
            {
                for (const auto* key : { "Strength", "Speed", "Endurance", "Athletics", "Acrobatics" })
                    if (selected->second.contains(key))
                        world.setAttribute(actor, key, selected->second.at(key), true);
                world.mInventorySystem->applyTraining(actor);
                world.mInventorySystem->updateLoad(actor->mState.mId);
            }
            auto state = actor->mState;
            for (const auto& [key, value] : actor->mMechanics["MWProfile"])
            {
                world.setAttribute(actor, key, value, true);
                if (key == "Name")
                {
                    state.mName = std::get<std::string>(value);
                    for (const auto& node : { player, world.find(player->mState.mCharacter) })
                    {
                        auto updated = node->mState;
                        updated.mName = state.mName;
                        world.put(std::move(updated));
                    }
                }
                if (state.mMorrowind && key == "Race")
                    state.mMorrowind->mRace = std::get<std::string>(value);
                if (state.mMorrowind && key == "Class")
                    state.mMorrowind->mClass = std::get<std::string>(value);
            }
            world.put(std::move(state));
            world.refresh(player->mState.mId);
        }
    }

    std::string Runtime::attachment(const ObjectPtr& object) const
    {
        const auto entry = mCatalog.mAttachments.find(recordId(object));
        return entry == mCatalog.mAttachments.end() ? "" : entry->second;
    }

    ObjectPtr Runtime::find(const ObjectPtr& player, std::string_view ref) const
    {
        const auto actor = player ? mWorld.find(player->mState.mActor) : nullptr;
        if (Misc::StringUtils::ciEqual(ref, "player"))
            return actor;

        ObjectPtr match;
        for (const auto& [id, object] : mWorld.objects())
        {
            if (!object->mState.mParent.starts_with("cell:") || recordId(object) != lower(ref)
                || (actor && !mWorld.mReplication.interacts(actor, object)))
                continue;
            if (actor && object->mState.mParent == actor->mState.mParent)
                return object;
            match = object;
        }
        return match;
    }

    Attributes& Runtime::storage(const ObjectPtr& player, std::string_view name, bool global) const
    {
        const auto& scopes = global ? mGlobalScopes : mScriptScopes;
        const auto scope = scopes.find(std::string(name));
        if (scope != scopes.end() && scope->second == "Session")
            return mTemporary["session"];
        if (scope != scopes.end() && (scope->second == "Character" || scope->second == "CharacterObject"))
        {
            if (!player)
                throw std::runtime_error("A character is required for " + std::string(name));
            return mWorld.find(player->mState.mActor)->mMechanics["MWScript"];
        }
        return mClock->mMechanics["MWScript"];
    }

    bool Runtime::run(const std::string& name, const ObjectPtr& player, const ObjectPtr& owner, bool activation)
    {
        const auto key = name + "/" + (owner ? owner->mState.mId : "") + "/" + (player ? player->mState.mCharacter : "");
        if (mDisabled.contains(key))
            return false;

        try
        {
            const auto& program = compile(name);
            if (program.mFailed)
                return false;
            Invocation frame(*this, program, name, player, owner, activation);
            mActive = &frame;
            mInterpreter.run(program.mCode, frame, 20000);
            mActive = nullptr;
            return frame.mApply || (activation && !frame.mActivationChecked);
        }
        catch (const std::exception& error)
        {
            mActive = nullptr;
            mDisabled.insert(key);
            if (mUnsupported.insert(name + "/" + error.what()).second)
                Log(Debug::Warning) << "SERVER MWScript " << name << ": " << error.what();
            return false;
        }
    }

    void Runtime::joined(const ObjectPtr& player)
    {
        if (!player || !mClock)
            return;

        auto& globals = storage(player, "chargenstate", true);
        if (!globals.contains("var/chargenstate"))
            globals["var/chargenstate"] = mWorld.mNewGame ? 1.0 : -1.0;

        const auto start = [&](const std::string& name) {
            if (mCatalog.mScripts.contains(name))
                storage(player, name, false).try_emplace("running/" + name, true);
        };
        start("main");
        for (const auto& name : mCatalog.mStartScripts)
            start(name);

        auto actor = mWorld.find(player->mState.mActor);
        if (std::get<double>(globals.at("var/chargenstate")) >= 0)
        {
            auto& profile = actor->mMechanics["MWProfile"];
            for (const auto* key : { "InventoryMenuEnabled", "MagicMenuEnabled", "MapMenuEnabled", "StatsMenuEnabled" })
                profile.try_emplace(key, false);
        }
        applyProfile(mWorld, player);

        const auto& pending = actor->mMechanics["MWPrompt"];
        if (pending.contains("type") && pending.contains("text"))
        {
            const bool review = pending.contains("returnToReview");
            std::string finalMenu;
            if (pending.contains("finalMenu"))
                finalMenu = std::get<std::string>(pending.at("finalMenu"));
            else if (pending.contains("returnToClass"))
                finalMenu = "Class";
            else if (pending.contains("returnToRace"))
                finalMenu = "Race";

            std::vector<std::string> options;
            while (options.size() < 64 && pending.contains(std::to_string(options.size())))
                options.push_back(std::get<std::string>(pending.at(std::to_string(options.size()))));
            prompt(player, std::get<std::string>(pending.at("type")), std::get<std::string>(pending.at("text")),
                std::move(options), pending.contains("speaker") ? std::get<std::string>(pending.at("speaker")) : "");
            // Older saves stored speech and notifications as pending choices.
            if (!player->mState.mInteraction)
                actor->mMechanics.erase("MWPrompt");
            else if (review)
                actor->mMechanics["MWPrompt"]["returnToReview"] = true;
            if (!finalMenu.empty())
                actor->mMechanics["MWPrompt"]["finalMenu"] = finalMenu;
        }

        // Vanilla advances global scripts before the first frame so placement happens before input.
        if (mWorld.mNewGame)
        {
            for (int i = 0; i < 5; ++i)
                globalsFor(player, true);
            mWorld.mNewGame = false;
        }
        mWorld.mSimulationDirty = true;
    }

    void Runtime::globalsFor(const ObjectPtr& player, bool world)
    {
        const auto advance = [&](const Attributes& state, const ObjectPtr& subject) {
            std::vector<std::string> scripts;
            for (const auto& [key, value] : state)
                if (key.starts_with("running/") && value == LuaV2::Value(true))
                    scripts.push_back(key.substr(8));
            for (const auto& name : scripts)
                if (state.at("running/" + name) == LuaV2::Value(true))
                    run(name, subject, {});
        };
        if (world)
        {
            advance(mTemporary["session"], mPrivate ? player : nullptr);
            advance(mClock->mMechanics["MWScript"], mPrivate ? player : nullptr);
        }
        if (player)
            advance(mWorld.find(player->mState.mActor)->mMechanics["MWScript"], player);
    }

    void Runtime::step(double seconds)
    {
        mSeconds = seconds;
        auto& pending = mClock->mMechanics["MWPendingEnable"];
        std::vector<ObjectPtr> players;
        std::vector<std::pair<ObjectPtr, std::string>> locals;
        for (const auto& [key, object] : mWorld.objects())
        {
            if (object->mState.mKind == LuaV2::Kind::Player)
                players.push_back(object);
            else if ((object->mState.mParent.starts_with("cell:") || object->mState.mParent.starts_with("inventory:actor:"))
                && !object->mState.mRecord.empty())
            {
                if (!pending.empty())
                {
                    auto entry = pending.extract(recordId(object));
                    if (entry)
                    {
                        mWorld.setAttribute(object, "Disabled", entry.mapped(), true);
                        mWorld.mSimulationDirty = true;
                    }
                }
                auto script = attachment(object);
                if (!script.empty())
                    locals.emplace_back(object, std::move(script));
            }
        }

        bool first = true;
        std::set<std::string> visited;
        for (const auto& player : players)
        {
            const auto actor = mWorld.find(player->mState.mActor);
            auto& status = mTemporary[player->mState.mCharacter];

            for (const auto& [owner, name] : locals)
            {
                const bool carried = owner->mState.mParent == "inventory:" + actor->mState.mId;
                if (!owner->mValid || (!carried && owner->mState.mParent != actor->mState.mParent)
                    || !mWorld.mReplication.interacts(actor, owner))
                    continue;
                const auto scope = mScriptScopes.find(name);
                const bool personal = scope != mScriptScopes.end()
                    && (scope->second == "CharacterObject" || scope->second == "Character");
                if (!personal && !visited.insert(owner->mState.mId).second)
                    continue;
                if (!mPrivate && !personal && !carried)
                    run(name, {}, owner);
                else
                    run(name, player, owner);
            }
            globalsFor(player, first);
            status["cell"] = actor->mState.mParent;
            first = false;
        }
    }

    void Runtime::pickedUp(const ObjectPtr& player, const ObjectPtr& owner)
    {
        const auto name = attachment(owner);
        if (name.empty() || !player)
            return;
        auto& state = storage(player, name, false);
        const auto key = "object/" + owner->mState.mId + "/" + name + "/onpcadd";
        state[key] = 1.0;
        run(name, player, owner);
        state.erase(key);
    }

    bool Runtime::activate(const ObjectPtr& player, const ObjectPtr& owner)
    {
        const auto name = attachment(owner);
        return !name.empty() && !run(name, player, owner, true);
    }

    void Runtime::prompt(const ObjectPtr& player, std::string type, std::string text, std::vector<std::string> options,
        std::string speaker)
    {
        if (type == "Review")
            options = { "OK", "Back", "Name", "Race", "Class", "BirthSign" };

        const bool speech = type == "Voice";
        const bool notification = type == "Message" && options.empty();
        if (!player || (!speech && !notification && player->mState.mInteraction)
            || text.size() > 2048 || (options.empty() && !notification) || options.size() > 64
            || std::ranges::any_of(options, [](const auto& label) { return label.empty() || label.size() > 256; }))
            throw std::runtime_error("Invalid or overlapping MWScript prompt");

        if (speech)
        {
            auto state = player->mState;
            state.mSpeech = LuaV2::Speech{ ++mRevision, std::move(speaker), std::move(options.front()), std::move(text) };
            mWorld.put(std::move(state));
            return;
        }
        if (notification)
        {
            // Remote event strings are limited to 512 bytes. Deliver the entire message in one event.
            LuaV2::RemoteMessage event{ "Numidium.Notification", {}, player->mState.mId };
            for (std::size_t offset = 0; offset < text.size(); offset += 512)
                event.mArguments.emplace_back(text.substr(offset, 512));
            mWorld.mReplication.mOutgoing.push_back(std::move(event));
            return;
        }

        auto& pending = mWorld.find(player->mState.mActor)->mMechanics["MWPrompt"];
        pending.clear();
        pending["type"] = type;
        pending["text"] = text;
        if (!speaker.empty())
            pending["speaker"] = speaker;
        for (std::size_t i = 0; i < options.size(); ++i)
            pending[std::to_string(i)] = options[i];
        mWorld.mSimulationDirty = true;
        auto state = player->mState;
        state.mInteraction = LuaV2::Interaction{ "mwscript:" + type, ++mRevision, std::move(text),
            std::move(options), std::move(speaker) };
        if (type == "Review" || type == "Class")
        {
            const auto actor = mWorld.find(state.mActor);
            auto& data = state.mInteraction->mData;
            if (const auto selected = actor->mMechanics.find("MWClass"); selected != actor->mMechanics.end())
            {
                const auto& values = selected->second;
                if (type == "Review")
                    for (const auto& [key, value] : values)
                        if (std::holds_alternative<double>(value))
                            data[key] = value;

                if (values.contains("Custom"))
                    for (const auto& [key, value] : values)
                        if (std::holds_alternative<std::string>(value) || key == "Specialization" || key == "Custom")
                            data[key] = value;
            }
            const auto& profile = actor->mMechanics["MWProfile"];
            for (const auto* key : { "Name", "Race", "Class", "BirthSign" })
                if (profile.contains(key))
                    data[key] = profile.at(key);
        }
        mWorld.put(std::move(state));
    }

    void Runtime::respond(const ObjectPtr& player, const LuaV2::InteractionChoice& response)
    {
        const auto& page = *player->mState.mInteraction;
        if (page.mRevision != response.mRevision || (response.mIndex == 0 && !page.mOptions.empty())
            || response.mIndex > page.mOptions.size())
            return;
        const auto type = page.mTarget.substr(9);
        auto actor = mWorld.find(player->mState.mActor);
        auto& profile = actor->mMechanics["MWProfile"];
        const auto& pending = actor->mMechanics["MWPrompt"];
        const bool review = pending.contains("returnToReview");
        const auto step = std::ranges::find(characterMenus, type);
        const auto last = pending.contains("finalMenu")
            ? std::ranges::find(characterMenus, std::get<std::string>(pending.at("finalMenu")))
            : step;
        if (step != characterMenus.end() && last == characterMenus.end())
            return;
        const bool back = step != characterMenus.end() && step != characterMenus.begin() && response.mIndex == 2;
        if ((step == characterMenus.end() || type == "Name") && !response.mFields.empty())
            return;
        std::string editMenu;
        if (type == "Review")
        {
            if (!response.mText.empty())
                return;
            const auto& action = page.mOptions.at(response.mIndex - 1);
            if (action != "OK")
                editMenu = action == "Back" ? "BirthSign" : action;
        }
        else if (type == "Class")
        {
            if (!response.mText.empty() || (back && !response.mFields.empty()))
                return;
            if (!back && !selectClass(mWorld, mCatalog, actor, response.mFields))
                return;
        }
        else if (type == "Race")
        {
            const auto& fields = response.mFields;
            if (!response.mText.empty() || !validAppearance(mCatalog, fields))
                return;
            profile["Race"] = fields[0];
            profile["Female"] = fields[1] == "Female";
            profile["Head"] = fields[2];
            profile["Hair"] = fields[3];
            if (actor->mMechanics.contains("MWClass") && mWorld.mInventorySystem)
                updateStartingStats(mWorld.mInventorySystem->catalog(), actor);
        }
        else if (type == "Name")
        {
            if (response.mText.empty() || response.mText.size() > 64 || response.mText.front() == ' '
                || response.mText.back() == ' ' || response.mText.find_first_of("\r\n\t") != std::string::npos)
                return;
            profile[type] = response.mText;
        }
        else if (type == "BirthSign")
        {
            const auto signs = mCatalog.mOptions.find(type);
            if (!response.mText.empty())
                return;
            if (!back || !response.mFields.empty())
            {
                if (response.mFields.size() != 1 || signs == mCatalog.mOptions.end()
                    || !signs->second.contains(response.mFields.front()))
                    return;
                profile[type] = response.mFields.front();
            }
        }
        else if (type == "Message" && !page.mOptions.empty())
            mTemporary[player->mState.mCharacter]["button"] = double(response.mIndex - 1);

        const auto speaker = page.mSpeaker;
        actor->mMechanics.erase("MWPrompt");
        if (profile.contains(type))
            applyProfile(mWorld, player, (type == "Class" && !back) || type == "Race");
        mWorld.mSimulationDirty = true;
        auto state = player->mState;
        state.mInteraction.reset();
        mWorld.put(std::move(state));
        if (!editMenu.empty() || back || step < last)
        {
            const auto next = !editMenu.empty() ? std::ranges::find(characterMenus, editMenu)
                                               : (back ? step - 1 : step + 1);
            std::vector<std::string> options{ "OK" };
            if (next != characterMenus.begin())
                options.emplace_back("Back");
            prompt(player, std::string(*next), "", std::move(options), speaker);
            auto& nextPrompt = actor->mMechanics["MWPrompt"];
            if (review || !editMenu.empty())
                nextPrompt["returnToReview"] = true;
            if (editMenu.empty() && next != last)
                nextPrompt["finalMenu"] = std::string(*last);
        }
        else if (review)
            prompt(player, "Review", "", {}, speaker);
    }
}
