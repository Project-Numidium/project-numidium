#include <components/network/content.hpp>
#include <components/network/movementtick.hpp>
#include <iostream>
#include <iomanip>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <components/esmloader/worldcontent.hpp>
#include <components/luav2/bundle.hpp>
#include <components/luav2/morrowindrecords.hpp>
#include <components/navigation/navigator.hpp>
#include <components/network/activationprotocol.hpp>
#include <components/network/combatprotocol.hpp>
#include <components/network/inventorysave.hpp>
#include <components/network/sessionscripts.hpp>
#include <components/persistence/database.hpp>

#include <components/physics/scene.hpp>
#include <components/resource/collisionshape.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <stdexcept>

namespace
{
    using namespace Network;
    using namespace LuaV2;

    void require(bool result, const char* message)
    {
        if (!result)
            throw std::runtime_error(message);
    }

    double number(const ObjectPtr& actor, const std::string& name)
    {
        const auto& attrs = actor->mState.mAttributes;
        if (!attrs.contains(name))
            throw std::runtime_error("Missing combat attribute: " + name);
        return std::get<double>(attrs.at(name));
    }

    std::shared_ptr<EsmLoader::WorldContent> arena()
    {
        auto content = std::make_shared<EsmLoader::WorldContent>();
        content->mCellName = "Arena";
        auto& catalog = content->mInventory;
        auto& player = catalog.mActors["record:player"];
        player.mSpells = { "bolt", "veil", "touch", "open" };
        player.mSkills = { { "Mysticism", 100 }, { "Alchemy", 1 }, { "HandToHand", 100 } };
        catalog.mCombatStats["record:player"] = { { "MaxHealth", 100.0 }, { "MaxMagicka", 90.0 },
            { "MajorAlchemy", true }, { "Speed", 40.0 } };
        for (const auto& id : player.mSpells)
            catalog.mSpells[id] = { id, 5 };
        catalog.mMagic["spell:bolt"] = { 0, 5, { { "FireDamage", {}, 2, 0, 2, 10, 10 } } };
        catalog.mMagic["spell:veil"] = { 0, 5, { { "Chameleon", {}, 0, 0, 1, 40, 40 } } };
        catalog.mMagic["spell:touch"] = { 0, 5, { { "DamageHealth", {}, 1, 0, 0, 2, 2 } } };
        catalog.mMagic["spell:open"] = { 0, 5, { { "Open", {}, 1, 0, 0, 50, 50 } } };
        catalog.mMagic["record:medicine"] = { 0, 0, { { "RestoreHealth", {}, 0, 0, 0, 5, 5 } } };
        catalog.mEffects["FireDamage"] = { { "Harmful", true }, { "Resistance", std::string("ResistFire") } };
        catalog.mEffects["DamageHealth"] = { { "Harmful", true } };
        catalog.mRecords["record:medicine"] = { .mKind = Kind::Potion, .mName = "Medicine", .mRecord = "record:medicine",
            .mStack = ItemStack{} };
        catalog.mRecords["record:ring"] = { .mKind = Kind::Clothing, .mName = "Ring", .mRecord = "record:ring",
            .mStack = ItemStack{ .mLegacy = { .mCharge = 6 } } };
        catalog.mEnchantments["record:ring"] = "burst";
        catalog.mMagic["enchantment:burst"] = { 2, 6, { { "DamageHealth", {}, 1, 5, 0, 3, 3 } } };
        catalog.mContents["record:player"].mEntries = { { "record:medicine", 1 }, { "record:ring", 1 } };
        ObjectState target{ .mId = "500", .mKind = Kind::NPC, .mName = "Target", .mParent = "cell:Arena",
            .mRecord = "record:target", .mPosition = { 300, 0, 0 }, .mNetworkId = 500,
            .mAttributes = { { "Scripted", true }, { "ResistFire", 50.0 } } };
        catalog.mRecords[target.mRecord] = target;
        catalog.mPlaced.push_back(target);
        catalog.mPlaced.push_back({ .mId = "501", .mKind = Kind::Container, .mParent = "cell:Arena",
            .mPosition = { 50, 0, 0 }, .mNetworkId = 501,
            .mAttributes = { { "Locked", true }, { "LockLevel", 40.0 } } });
        return content;
    }

    constexpr float east = std::numbers::pi_v<float> / 2;

    Physics::Body box(unsigned id, Physics::Point center)
    {
        auto shape = std::make_shared<Resource::CollisionShape>();
        shape->mRoot = Physics::Box{ { 6, 6, 70 } };
        return { id, std::move(shape), { center } };
    }

    void verifyMapMagic(SessionMode mode)
    {
        auto content = arena();
        auto& catalog = content->mInventory;
        catalog.mMagic["spell:veil"] = { 0, 5, { { "DetectKey", {}, 0, 0, 2, 10, 10 },
            { "DetectAnimal", {}, 0, 0, 2, 10, 10 }, { "DetectEnchantment", {}, 0, 0, 2, 10, 10 } } };
        catalog.mMagic["spell:open"] = { 0, 5, { { "Mark" } } };
        catalog.mMagic["spell:touch"] = { 0, 5, { { "Recall" } } };
        auto bundle = std::make_shared<Bundle>();
        auto records = std::make_shared<RecordCatalog>();
        records->insert({ &MorrowindRecords::Miscellaneous, "key", "Key", {}, { { "IsKey", true } } });
        records->insert({ &MorrowindRecords::Clothing, "ring", "Ring", {},
            { { "Type", 8. }, { "EnchantmentId", std::string("ward") } } });
        records->insert({ &MorrowindRecords::Enchantment, "ward", {}, {}, { { "Type", 3. } }, {},
            { { "Effects", { { { "EffectId", std::string("ResistShock") }, { "Min", 15. }, { "Max", 15. },
                { "SkillId", std::string{} }, { "AttributeId", std::string{} } } } } } });
        records->insert({ &MorrowindRecords::Container, "box", "Box", {}, {}, {},
            { { "Contents", { { { "RecordId", std::string("ring") }, { "Count", 1. } } } } } });
        bundle->mRecords = records;
        catalog.mPlaced.back().mRecord = "record:box";
        WorldSession world({}, DoorState{ 502 }, {}, bundle, {}, content);
        world.startObjects();
        SessionScripts scripts(world, mode);
        auto& graph = *world.graph();
        const auto* player = world.createCharacter(AccountId::generate(), "Seer");
        world.addPlayer(*player);
        const auto id = std::to_string(player->mActor.mId);
        auto actor = graph.find("actor:" + id);
        actor->mState.mPosition = {};
        graph.mActiveCells.insert("cell:Arena");
        graph.put({ .mId = "503", .mKind = Kind::Creature, .mParent = "cell:Arena",
            .mPosition = { 120, 0, 0 }, .mNetworkId = 503, .mAttributes = { { "Scripted", true } } });
        ObjectState key{ .mId = "504", .mKind = Kind::Miscellaneous, .mParent = "cell:Arena",
            .mRecord = "record:key", .mPosition = { 175, 0, 0 }, .mNetworkId = 504, .mStack = ItemStack{} };
        graph.put(key);
        key.mId = "505";
        key.mNetworkId = 505;
        key.mPosition = { 100, 0, 200 };
        graph.put(key);
        key.mId = "506";
        key.mNetworkId = 506;
        key.mPosition = { 25, 0, 0 };
        graph.mReplication.edit(graph.put(key)).mScope = ReplicationScope::ServerOnly;

        const auto cast = [&](std::string spell) {
            graph.mCombatInputs.emplace_back(actor, CombatRequest{ 1, CombatAction::Cast, std::move(spell) });
            scripts.step(0.05);
        };
        const auto advance = [&](int ticks) {
            for (int i = 0; i < ticks; ++i)
                scripts.step(0.05);
        };
        const auto markers = [&]() {
            for (const auto& event : graph.mReplication.mOutgoing)
            {
                if (event.mName != "Numidium.DetectionMarkers")
                    continue;
                require(event.mPlayer == "player:" + id, "Detection leaked to other players");
                return std::get<std::string>(event.mArguments.at(1));
            }
            throw std::runtime_error("Missing player map update");
        };
        cast("veil");
        advance(6);
        require(markers() == "Animal 120 0\nEnchantment 50 0\nKey 175 0\n", "Wrong detection targets or range");
        require(!graph.find("inventory:501")->mState.mResolved, "Detection rolled container contents");
        graph.mReplication.mOutgoing.clear();
        advance(6);
        require(std::ranges::none_of(graph.mReplication.mOutgoing,
            [](const auto& event) { return event.mName == "Numidium.DetectionMarkers"; }), "Repeated unchanged markers");
        advance(38);
        require(markers().empty(), "Expired detection left markers behind");
        graph.mReplication.mOutgoing.clear();

        actor->mState.mPosition = { 7, -42, 12 };
        actor->mState.mRotation.mZ = east;
        cast("open");
        require(markers() == "Mark 7 -42\n" && actor->mMechanics.contains("Mark"), "Missing Mark location");
        advance(22);
        actor->mState.mPosition = {};
        bool recalled = false;
        graph.mTravel = [&](const auto& source, const auto& destination) {
            recalled = source == actor && destination.mCell == "Arena" && destination.mPosition == Point{ 7, -42, 12 }
                && std::abs(destination.mYaw - east) < 0.001f;
            return true;
        };
        cast("touch");
        require(recalled, "Recall did not use the saved position and heading");

        ObjectPtr ring;
        for (const auto& [keyId, node] : graph.objects())
            if (node->mState.mRecord == "record:ring" && node->mState.mParent == "inventory:" + actor->mState.mId)
                ring = node;
        const auto wear = [&](InventoryAction action) {
            require(ring && world.inventory().execute(actor->mState.mId, { .mAction = action,
                .mTarget = ring->mState.mId, .mSlot = "LeftRing", .mRevision = ring->mState.mRevision }, true),
                "Ring change failed");
            advance(3);
        };
        wear(InventoryAction::Equip);
        require(number(actor, "ResistShock") == 15, "Worn enchantment missing or applied repeatedly");
        wear(InventoryAction::Unequip);
        require(number(actor, "ResistShock") == 0, "Unequipped enchantment left a modifier");

    }

    void verifyTelekinesis(SessionMode mode)
    {
        auto content = arena();
        content->mInventory.mMagic["spell:veil"] = { 0, 5, { { "Telekinesis", {}, 0, 0, 2, 10, 10 } } };
        auto bundle = std::make_shared<Bundle>();
        bundle->mContentNames.push_back("Morrowind.esm");
        WorldSession world({}, DoorState{ 502 }, {}, bundle, {}, content);
        world.startObjects();
        SessionScripts scripts(world, mode);
        const auto* player = world.createCharacter(AccountId::generate(), "Mystic");
        world.addPlayer(*player);
        auto& graph = *world.graph();
        const auto actor = graph.find("actor:" + std::to_string(player->mActor.mId));
        const auto container = graph.find("501");
        const auto npc = graph.find("500");
        const float base = graph.mActivationDistance;
        graph.mCombatInputs.emplace_back(actor, CombatRequest{ 1, CombatAction::Cast, "veil" });
        scripts.step(0.05);
        require(graph.interactionReach(actor->mState, container->mState) == base + 220,
            "Casting Telekinesis did not extend container reach");
        require(graph.interactionReach(actor->mState, npc->mState) == base, "Telekinesis extended NPC reach");
        for (int i = 0; i < 50; ++i)
            scripts.step(0.05);
        require(graph.interactionReach(actor->mState, container->mState) == base,
            "Telekinesis still applied after spell expiry");
    }

    void verifyMeleeReach()
    {
        // Same depth as base_anim.nif. A reach of 1 extends 128 units past both bodies.
        const auto swing = [](Point position, bool blocked = false, Point rotation = {}, bool second = false,
                               double reach = 1., Physics::ActorBounds bounds = { 29.28f, 133, 28.48f }) {
            auto content = arena();
            auto& catalog = content->mInventory;
            catalog.mRecords["record:blade"] = { .mKind = Kind::Weapon, .mRecord = "record:blade",
                .mStack = ItemStack{ .mLegacy = { .mCondition = 100, .mType = 1 } } };
            catalog.mCombatStats["record:blade"] = { { "Type", 1. }, { "Reach", reach }, { "Condition", 100. },
                { "Min", 1. }, { "Max", 5. } };
            catalog.mContents["record:player"].mEntries = { { "record:blade", 1 } };
            content->mActorBounds = [bounds](const auto& state, const auto*) {
                return state.mKind == Kind::Actor ? Physics::ActorBounds{ 29.28f, 133, 28.48f } : bounds;
            };
            auto& placed = content->mInventory.mPlaced;
            placed.front().mPosition = position;
            if (second)
            {
                auto nearer = placed.front();
                nearer.mId = "503";
                nearer.mNetworkId = 503;
                nearer.mPosition = { 45, 95, 0 };
                placed.push_back(nearer);
            }

            WorldSession world({}, DoorState{ 502 }, {}, std::make_shared<Bundle>(), {}, content);
            world.startObjects();
            auto& graph = *world.graph();
            graph.mGameSettings["fcombatdistance"] = 128.;
            graph.mGameSettings["fhandtohandreach"] = 0.5;
            SessionScripts scripts(world, SessionMode::Private);
            const auto* player = world.createCharacter(AccountId::generate(), "Fighter");
            world.addPlayer(*player);
            const auto actor = graph.find("actor:" + std::to_string(player->mActor.mId));
            graph.mActiveCells.insert(actor->mState.mParent);
            actor->mState.mRotation = rotation;
            const auto blade = graph.find("stack:1");
            require(blade && world.inventory().execute(actor->mState.mId, { .mAction = InventoryAction::Equip,
                .mTarget = blade->mState.mId, .mSlot = "CarriedRight", .mRevision = blade->mState.mRevision }, true),
                "Could not equip melee fixture");
            world.inventory().mCellLineOfSight = [blocked](const auto&, auto, auto, auto) { return !blocked; };
            graph.mCombatInputs.emplace_back(actor, CombatRequest{ 1, CombatAction::Attack, {} });
            for (int step = 0; step < 20; ++step)
                scripts.step(0.05);
            for (const auto& event : graph.mReplication.mOutgoing)
                if (event.mName == "Numidium.CombatOutcome")
                    return std::get<EventObject>(event.mArguments[0]).mId;
            return std::string{};
        };

        require(swing({ 0, 184, 0 }) == "500" && swing({ 0, 185, 0 }).empty(), "Incorrect melee depth");
        require(swing({ 0, 248, 0 }, false, {}, false, 1.5) == "500"
                && swing({ 0, 249, 0 }, false, {}, false, 1.5).empty(), "Incorrect longer weapon reach");
        require(swing({ 35, 153, -4 }) == "500", "Missed the angled SidestepTrigger approach");
        require(swing({ 89, 100, 0 }) == "500" && swing({ 90, 100, 0 }).empty(), "Wrong horizontal tolerance");
        require(swing({ 0, -100, 0 }).empty() && swing({ 0, 80, 128 }).empty(), "Hit behind or above reach");
        require(swing({ 0, 130, 0 }, false, { -1.4f, 0, 0 }).empty(), "Looking up ignored vertical tolerance");
        require(swing({ 0, 100, 0 }, true).empty(), "Melee reached through a wall");
        require(swing({ 0, 165, 0 }, false, {}, true) == "503", "Did not choose the nearest valid opponent");

        // HitProblem: the player looks down at a mudcrab while facing southeast.
        require(swing({ 68.22f, -86.87f, -7.34f }, false, { 0.5625f, 0, 2.3592f }, false, 1.,
                    { 40, 81.22f, 81.4f }) == "500",
            "A downward swing missed the mudcrab in front of the player");
        for (float yaw : { 0.f, east, -east, 2 * east })
        {
            const Point feet{ 65 * std::sin(yaw), 65 * std::cos(yaw), 0 };
            const Physics::ActorBounds low{ 16, 24, 16 };
            require(swing(feet, false, { 1.f, 0, yaw }, false, 1., low) == "500"
                    && swing(feet, false, { -1.f, 0, yaw }, false, 1., low).empty(),
                "Vertical melee tolerance depended on compass direction");
        }
    }

    void verifyInterception()
    {
        auto content = arena();
        auto& catalog = content->mInventory;
        catalog.mMagic["spell:bolt"] = { 0, 5,
            { { "DamageHealth", {}, 2, 0, 0, 4, 4 }, { "DamageHealth", {}, 2, 0, 0, 3, 3 } } };
        auto interceptor = catalog.mPlaced.front();
        interceptor.mId = "503";
        interceptor.mNetworkId = 503;
        interceptor.mPosition = { 150, 100, 0 };
        catalog.mPlaced.push_back(interceptor);

        WorldSession world({}, DoorState{ 502 }, {}, std::make_shared<Bundle>(), {}, content);
        world.startObjects();
        auto& graph = *world.graph();
        SessionScripts scripts(world);
        const auto* player = world.createCharacter(AccountId::generate(), "Mage");
        world.addPlayer(*player);
        const auto caster = graph.find("actor:" + std::to_string(player->mActor.mId));
        const auto bystander = graph.find("503");
        const auto target = graph.find("500");
        graph.mActiveCells.insert(caster->mState.mParent);
        caster->mState.mRotation.mZ = east;
        const auto advance = [&] {
            for (int i = 0; i < 30; ++i)
                scripts.step(0.05);
        };

        graph.mCombatInputs.emplace_back(caster, CombatRequest{ 1, CombatAction::Cast, "bolt" });
        scripts.step(0.05);
        require(number(caster, "Magicka") == 85, "Test bolt did not launch");
        require(caster->mMechanics.at("Pending1").at("EffectCount") == Value(2.)
                && !caster->mMechanics.contains("Pending2"),
            "A multi-effect spell must travel as one projectile");
        bystander->mState.mPosition.mY = 0;
        advance();
        require(number(bystander, "Health") == 93 && number(target, "Health") == 100,
            "Actor entering the flight path did not intercept the bolt");

        auto wall = std::make_shared<Physics::Scene>(Physics::Geometry{ box(999, { 100, 0, 70 }) });
        graph.mCellCasts["cell:Arena"] = [wall](const Physics::Query& query) { return wall->cast(query); };
        graph.mCombatInputs.emplace_back(caster, CombatRequest{ 2, CombatAction::Cast, "bolt" });
        scripts.step(0.05);
        require(number(caster, "Magicka") == 80, "Second bolt did not launch");
        advance();
        require(number(bystander, "Health") == 93 && number(target, "Health") == 100,
            "Bolt passed through a wall");
    }

    void addVoice(EsmLoader::WorldContent& content, const std::string& topic)
    {
        // Dialogue selectors run in the same MWScript context as the loaded game.
        content.mScripts.mScripts.emplace("test", "begin test\nend test\n");
        using C = ESM::DialogueCondition;
        auto& dialogue = content.mDialogues[ESM::RefId::stringRefId(topic)];
        dialogue.mType = ESM::Dialogue::Voice;
        auto& line = dialogue.mInfo.emplace_back();
        line.mRace = ESM::RefId::stringRefId("Imperial");
        line.mSound = "Vo/" + topic + ".wav";
        line.mResponse = topic == "attack" ? std::string(600, 'a') : topic;
        line.mSelects = {
            { .mValue = 50, .mFunction = C::Function_Health_Percent, .mComparison = C::Comp_Ge },
            { .mVariable = "Random100", .mValue = 0, .mFunction = C::Function_Global, .mComparison = C::Comp_Ge },
        };
    }

    auto countVoices(const World& graph, const std::string& topic)
    {
        const auto& events = graph.mReplication.mOutgoing;
        return std::count_if(events.begin(), events.end(), [&](const auto& event) {
            if (event.mName != "Numidium.Voice" || std::get<std::string>(event.mArguments.at(1)) != "Vo/" + topic + ".wav")
                return false;
            std::string subtitle;
            for (std::size_t i = 2; i < event.mArguments.size(); ++i)
                subtitle += std::get<std::string>(event.mArguments[i]);
            return subtitle == (topic == "attack" ? std::string(600, 'a') : topic);
        });
    }

    void verifyAmbientGreetings(SessionMode mode)
    {
        auto content = arena();
        addVoice(*content, "hello");
        auto& lines = content->mDialogues.at(ESM::RefId::stringRefId("hello")).mInfo;
        lines.front().mResultScript = "ForceGreeting";
        auto& silent = lines.emplace_front();
        silent.mRace = ESM::RefId::stringRefId("Imperial");
        silent.mSelects = { { .mValue = 0, .mFunction = ESM::DialogueCondition::Function_Hello,
            .mComparison = ESM::DialogueCondition::Comp_Eq } };
        auto& npc = content->mInventory.mPlaced.front();
        npc.mMorrowind = MorrowindActor{ .mRace = "Imperial" };
        npc.mPosition = { 180, 0, 0 };
        content->mInventory.mCombatStats[npc.mRecord]["Hello"] = 30.;
        WorldSession world({}, DoorState{ 502 }, {}, std::make_shared<Bundle>(), {}, content);
        world.startObjects();
        auto& graph = *world.graph();
        SessionScripts scripts(world, mode);
        const auto id = world.createCharacter(AccountId::generate(), "Visitor")->mActor.mId;
        world.addPlayer(world.players().at(id));
        const auto actor = graph.find("actor:" + std::to_string(id));
        const auto speaker = graph.find("500");
        graph.mActiveCells.insert(actor->mState.mParent);
        const auto advance = [&](int ticks) {
            for (int i = 0; i < ticks; ++i)
                scripts.step(0.05);
        };

        actor->mState.mPosition = { -1, 0, 0 };
        advance(12);
        actor->mState.mPosition = {};
        world.inventory().mCellLineOfSight = [](const ObjectState&, Point, Point, std::uint32_t) { return false; };
        advance(12);
        world.inventory().mCellLineOfSight = {};
        graph.setAttribute(actor, "Chameleon", 75., true);
        advance(12);
        graph.setAttribute(actor, "Chameleon", std::nullopt, true);
        graph.setAttribute(speaker, "Hello", 0., false);
        advance(12);
        require(graph.mVoice(speaker, actor, "hello", 55).mPath.empty(), "Silent Hello fell through to a generic line");
        graph.setAttribute(speaker, "Hello", 30., false);
        advance(5);
        require(countVoices(graph, "hello") == 0, "Greeted without two qualifying proximity checks");
        advance(6);
        const auto& flags = speaker->mState.mAttributes;
        require(countVoices(graph, "hello") == 1 && flags.contains("Greeting"), "Missing nearby Hello line");
        require(graph.mRequestedConversations.contains(actor->mState.mId)
                && graph.mRequestedConversations.at(actor->mState.mId) == speaker->mState.mId,
            "Hello result script did not request a conversation with the listener");
        advance(90);
        require(!flags.contains("Greeting") && speaker->mState.mRotation.mZ < -1.f, "Greeting did not turn and finish");
        actor->mState.mPosition = { -331, 0, 0 };
        advance(6);
        actor->mState.mPosition = {};
        advance(12);
        require(countVoices(graph, "hello") == 1, "Repeated greeting before the reset distance");
        actor->mState.mPosition = { -332, 0, 0 };
        advance(6);
        actor->mState.mPosition = {};
        advance(12);
        require(countVoices(graph, "hello") == 2, "Did not greet again after leaving and returning");
        graph.setAttribute(speaker, "ConversationTarget", actor->mState.mId, true);
        advance(6);
        require(!flags.contains("Greeting"), "Conversation did not interrupt the greeting gesture");
        graph.setAttribute(speaker, "ConversationTarget", std::nullopt, true);
        advance(12);
        require(countVoices(graph, "hello") == 2, "Repeated greeting immediately after conversation");

        if (mode == SessionMode::Multiplayer)
        {
            const auto guest = world.createCharacter(AccountId::generate(), "Guest")->mActor.mId;
            world.addPlayer(world.players().at(guest));
            graph.find("actor:" + std::to_string(guest))->mState.mPosition = {};
            advance(100);
            const auto& events = graph.mReplication.mOutgoing;
            require(countVoices(graph, "hello") == 3
                    && std::count_if(events.begin(), events.end(), [&](const auto& event) {
                           return event.mName == "Numidium.Voice" && event.mPlayer == "player:" + std::to_string(guest);
                       }) == 1,
                "Expected a separate greeting for the newly arrived guest");
        }
    }

    auto countSounds(const World& graph, const std::string& id)
    {
        const auto& events = graph.mReplication.mOutgoing;
        return std::count_if(events.begin(), events.end(), [&](const auto& event) {
            return event.mName == "Numidium.Sound3D" && std::get<std::string>(event.mArguments.at(1)) == id;
        });
    }

    void verifyLockedSounds(SessionMode mode)
    {
        WorldSession world({}, DoorState{ 502 }, {}, std::make_shared<Bundle>(), {}, arena());
        world.startObjects();
        SessionScripts scripts(world, mode);
        const auto* player = world.createCharacter(AccountId::generate(), "Explorer");
        world.addPlayer(*player);
        const auto id = player->mActor.mId;
        const std::string actor = "actor:" + std::to_string(id);
        auto& graph = *world.graph();
        const auto door = graph.find("502");
        const auto chest = graph.find("501");
        graph.setAttribute(door, "Locked", true, true);
        const auto activate = [&] {
            return world.activate(id, { 502, door->mState.mRevision, 1 }, scripts.activation());
        };
        const auto open = [&] {
            return world.inventory().execute(actor, { InventoryAction::Open, "501" }, false);
        };
        const auto soundedAt = [&](const ObjectPtr& source, const std::string& sound) {
            return countSounds(graph, sound) == 1
                && std::get<EventObject>(graph.mReplication.mOutgoing.back().mArguments.at(0)).mId == source->mState.mId;
        };

        const auto character = graph.find(actor);
        const auto start = character->mState.mPosition;
        character->mState.mPosition.mX += 1000;
        require(activate() == ActivationDecision::Reject && !open(), "Activated a distant lock");
        character->mState.mPosition = start;
        require(!graph.mInventoryRule(character, { InventoryAction::CheckAccess, "501" }, chest, {}),
            "Allowed passive access to a locked container");
        require(!countSounds(graph, "LockedDoor") && !countSounds(graph, "LockedChest"),
            "A distant or passive check played a lock sound");

        require(activate() == ActivationDecision::Reject && !door->mState.mOpen && soundedAt(door, "LockedDoor"),
            "Locked door did not play a single spatial lock sound");
        require(!open() && !graph.find("inventory:501")->mState.mResolved && soundedAt(chest, "LockedChest"),
            "Locked container did not play a single spatial lock sound");
        graph.setAttribute(door, "Locked", false, true);
        graph.setAttribute(chest, "Locked", false, true);
        graph.setAttribute(chest, "Trapped", true, true);
        require(!open() && countSounds(graph, "LockedChest") == 1, "Trap played a lock sound");
        graph.setAttribute(chest, "Trapped", false, true);
        require(activate() == ActivationDecision::Standard && open(), "Unlocked object failed to open");
        require(countSounds(graph, "LockedDoor") == 1 && countSounds(graph, "LockedChest") == 1,
            "Successful activation played a lock sound");
    }

    void verifyDialogueFilters()
    {
        using C = ESM::DialogueCondition;
        auto content = arena();
        addVoice(*content, "hit");
        auto& npc = content->mInventory.mPlaced.front();
        npc.mMorrowind = MorrowindActor{ .mFaction = "guild", .mRace = "Imperial", .mFactionRank = 1,
            .mBaseDisposition = 50 };
        content->mInventory.mRecords["record:player"].mMorrowind.emplace();
        auto& greeting = content->mDialogues[ESM::RefId::stringRefId("Greeting 1")];
        greeting.mType = ESM::Dialogue::Greeting;
        auto& first = greeting.mInfo.emplace_back();
        first.mActor = ESM::RefId::stringRefId("TARGET");
        first.mPcFaction = ESM::RefId::stringRefId("Guild");
        first.mData.mPCrank = 2;
        first.mResponse = "Eligible";
        first.mResultScript = "ModPCFacRep 7 \"guild\"\nplayer->ModReputation 3";
        first.mSelects = {
            { .mVariable = "Bandit", .mValue = 1, .mFunction = C::Function_Dead, .mComparison = C::Comp_Ge },
            { .mValue = 1, .mFunction = C::Function_FactionRankDifference, .mComparison = C::Comp_Eq },
            { .mValue = 99, .mFunction = C::Function_PcMysticism, .mComparison = C::Comp_Gt },
            { .mVariable = "missing", .mValue = 0, .mFunction = C::Function_NotLocal, .mComparison = C::Comp_Eq },
            { .mVariable = "Balmora", .mFunction = C::Function_NotCell },
            { .mValue = 3, .mFunction = C::Function_PcReputation, .mComparison = C::Comp_Ls },
        };
        auto& promoted = greeting.mInfo.emplace_back();
        promoted.mResponse = "Qualified";
        promoted.mSelects = {
            { .mValue = 3, .mFunction = C::Function_RankRequirement, .mComparison = C::Comp_Eq },
            { .mValue = -20, .mFunction = C::Function_FacReactionLowest, .mComparison = C::Comp_Le },
            { .mValue = 1, .mFunction = C::Function_PcCommonDisease, .mComparison = C::Comp_Eq },
            { .mValue = 1, .mFunction = C::Function_PcBlightDisease, .mComparison = C::Comp_Ne },
            { .mValue = 1, .mFunction = C::Function_TalkedToPc, .mComparison = C::Comp_Eq },
        };
        auto& fallback = greeting.mInfo.emplace_back();
        fallback.mResponse = "Fallback";

        auto records = std::make_shared<RecordCatalog>();
        RecordDefinition guild{ &MorrowindRecords::Faction, "guild" };
        guild.mArrays["Attributes"] = { std::string("Strength"), std::string("Speed") };
        guild.mArrays["Skills"] = { std::string("Mysticism"), std::string("Alchemy"), std::string("HandToHand") };
        guild.mRows["RankRequirements"].assign(4, { { "Reputation", 7. }, { "PrimarySkill", 90. },
            { "FavouredSkill", 1. }, { "Attribute1", 30. }, { "Attribute2", 40. } });
        guild.mRows["Reactions"].push_back({ { "FactionId", std::string("rivals") }, { "Reaction", -20. } });
        records->insert(std::move(guild));
        records->insert({ &MorrowindRecords::Spell, "disease", {}, {}, { { "Type", 3. } } });
        auto scriptsBundle = std::make_shared<Bundle>();
        scriptsBundle->mRecords = records;
        auto& player = content->mInventory.mActors["record:player"];
        player.mAttributes = { { "Strength", 30 }, { "Speed", 40 } };
        player.mSpells.insert("disease");
        content->mInventory.mSpells["disease"] = { "Disease", 0 };

        WorldSession world({}, DoorState{ 502 }, {}, scriptsBundle, {}, content);
        world.startObjects();
        SessionScripts scripts(world);
        auto& graph = *world.graph();
        const auto id = world.createCharacter(AccountId::generate(), "Visitor")->mActor.mId;
        world.addPlayer(world.players().at(id));
        const auto visitor = graph.find("actor:" + std::to_string(id));
        const auto speaker = graph.find("500");
        auto& ranks = visitor->mMechanics["FactionRanks"];
        ranks["guild"] = 2.;
        const auto greet = [&]() {
            const auto response = graph.mInteract(visitor, speaker, -1);
            require(response.has_value(), "No matching dialogue");
            require(response->mData.at("Disposition") == Value(40.), "Common disease did not reduce disposition");
            return response->mText;
        };
        require(greet() == "Fallback", "Unmet death condition passed");
        graph.find("simulation")->mMechanics["Deaths"]["bandit"] = 1.;
        ranks["guild"] = 1.;
        require(greet() == "Fallback", "Unmet faction rank passed");
        ranks["guild"] = 2.;
        require(greet() == "Eligible", "Combined dialogue conditions did not match");
        require(visitor->mMechanics.at("FactionReputation").at("guild") == Value(7.)
                && visitor->mMechanics.at("Reputation").at("Value") == Value(3.),
            "Dialogue did not apply character reputation changes");
        require(greet() == "Fallback", "The next greeting reused stale reputation");
        ranks["rivals"] = 0.;
        require(greet() == "Qualified", "Rank, reaction, history or disease filter failed");
        visitor->mMechanics["FactionReputation"]["guild"] = 6.;
        require(greet() == "Fallback", "Promotion ignored the reputation threshold");
    }

    void verifyDisposition()
    {
        auto content = arena();
        // Load the MWScript runtime for the greeting's GetDisposition check.
        content->mScripts.mScripts.emplace("test", "begin test\nend test\n");
        auto& catalog = content->mInventory;
        catalog.mPlaced.front().mMorrowind
            = MorrowindActor{ .mFaction = "guild", .mRace = "Imperial", .mBaseDisposition = 50 };
        catalog.mRecords["record:player"].mMorrowind.emplace();
        catalog.mActors["record:player"].mAttributes["Personality"] = 50;
        catalog.mActors["record:player"].mSkills["Speechcraft"] = 15;
        catalog.mRecords["record:gold_001"] = { .mKind = Kind::Miscellaneous, .mName = "Gold",
            .mRecord = "record:gold_001", .mStack = ItemStack{} };
        catalog.mContents["record:player"].mEntries.push_back({ "record:gold_001", 118 });
        for (const auto* topic : { "Admire Success", "Intimidate Success", "Taunt Success", "Bribe Success" })
        {
            auto& response = content->mDialogues[ESM::RefId::stringRefId(topic)];
            response.mType = ESM::Dialogue::Persuasion;
            response.mInfo.emplace_back().mResponse = topic;
        }
        auto& greeting = content->mDialogues[ESM::RefId::stringRefId("Greeting 1")];
        greeting.mType = ESM::Dialogue::Greeting;
        auto& friendly = greeting.mInfo.emplace_back();
        friendly.mResponse = "Friendly";
        friendly.mData.mDisposition = 50;
        auto& wary = greeting.mInfo.emplace_back();
        wary.mResponse = "Wary";
        wary.mResultScript = "if ( GetDisposition < 50 )\nplayer->ModReputation 1\nendif";

        auto bundle = std::make_shared<Bundle>();
        auto records = std::make_shared<RecordCatalog>();
        RecordDefinition guild{ &MorrowindRecords::Faction, "guild" };
        guild.mRows["Reactions"] = { { { "FactionId", std::string("guild") }, { "Reaction", 2. } },
            { { "FactionId", std::string("rivals") }, { "Reaction", -3. } } };
        records->insert(std::move(guild));
        bundle->mRecords = records;
        WorldSession world({}, DoorState{ 502 }, {}, bundle, {}, content);
        world.startObjects();
        auto& graph = *world.graph();
        graph.mGameSettings["fdispweapondrawn"] = -12.;
        graph.mGameSettings["fdispcrimemod"] = 0.25;
        graph.mGameSettings["iperminchance"] = 100.;
        graph.mGameSettings["fperdierollmult"] = 0.;
        graph.mGameSettings["iperminchange"] = 3.;
        SessionScripts scripts(world);
        const auto id = world.createCharacter(AccountId::generate(), "Visitor")->mActor.mId;
        world.addPlayer(world.players().at(id));
        const auto actor = graph.find("actor:" + std::to_string(id));
        const auto speaker = graph.find("500");
        unsigned sequence = 0;
        const auto greet = [&](Stance stance, double expected) {
            world.stepPlayer(id, MovementIntent{ ++sequence, { .mStance = stance } }, scripts.movement(), 0.05);
            const auto page = graph.mInteract(actor, speaker, -1);
            require(page.has_value(), "No greeting for disposition test");
            const double actual = std::get<double>(page->mData.at("Disposition"));
            if (actual != expected)
                throw std::runtime_error("Disposition at greeting " + std::to_string(sequence) + " was "
                    + std::to_string(actual) + ", expected " + std::to_string(expected));
            require(page->mText == (expected >= 50 ? "Friendly" : "Wary"), "Greeting ignored disposition");
        };
        greet(Stance::Relaxed, 50);
        greet(Stance::Weapon, 38);
        require(actor->mMechanics.at("Reputation").at("Value") == Value(1.),
            "MWScript GetDisposition ignored the drawn weapon");
        greet(Stance::Spell, 50);
        greet(Stance::Relaxed, 50);
        auto& ranks = actor->mMechanics["FactionRanks"];
        ranks["rivals"] = 2.;
        greet(Stance::Relaxed, 32);
        ranks["guild"] = 1.;
        greet(Stance::Relaxed, 59);
        graph.find("simulation")->mMechanics["FactionReaction/guild"]["guild"] = 4.;
        greet(Stance::Relaxed, 68);
        actor->mMechanics["Expelled"]["guild"] = true;
        greet(Stance::Relaxed, 50);
        actor->mMechanics["CrimeDisposition"]["500"] = -4.;
        greet(Stance::Relaxed, 46);
        actor->mMechanics.erase("CrimeDisposition");
        graph.setAttribute(actor, "Race", std::string("imperial"), true);
        graph.setAttribute(actor, "Personality", 60., true);
        graph.setAttribute(actor, "Bounty", 8., true);
        graph.setAttribute(speaker, "Charm", 10., true);
        greet(Stance::Weapon, 56);
        const auto persuade = [&](int index, double gold, std::string_view text, double disposition) {
            const auto menu = graph.mInteract(actor, speaker, 1);
            require(menu && !menu->canClose() && menu->mData.at("Persuading") == Value(true)
                    && menu->mData.at("Gold") == Value(gold) && menu->mOptions.size() == 7,
                "Wrong persuasion options or gold");
            const auto page = graph.mInteract(actor, speaker, index);
            require(page && page->canClose() && page->mText == text
                    && page->mData.at("Disposition") == Value(disposition),
                "Wrong persuasion response or temporary disposition");
        };
        persuade(1, 118, "", 56); // Cancel
        persuade(7, 118, "", 56); // Unaffordable even if a client submits it
        persuade(2, 118, "Admire Success", 59);
        require(graph.find("inventory:" + actor->mState.mId)->mPrivate.at("Disposition:500") == Value(53.),
            "Persuasion saved temporary modifiers into base disposition");
        greet(Stance::Relaxed, 71);
        graph.setAttribute(speaker, "Fight", 40., true);
        graph.setAttribute(speaker, "Flee", 20., true);
        persuade(3, 118, "Intimidate Success", 74);
        require(speaker->mPrivate.at("Fight") == Value(37.)
                && speaker->mPrivate.at("Flee") == Value(23.), "Intimidation ignored AI settings");
        greet(Stance::Relaxed, 68);
        persuade(4, 118, "Taunt Success", 65);
        require(speaker->mPrivate.at("Fight") == Value(40.)
                && speaker->mPrivate.at("Flee") == Value(20.), "Taunt ignored AI settings");
        persuade(5, 118, "Bribe Success", 68);
        persuade(6, 108, "Bribe Success", 71);
        persuade(1, 8, "", 71);
        unsigned received = 0;
        for (const auto& [key, item] : graph.objects())
        {
            const auto& state = item->mState;
            if (state.mParent == "inventory:500" && state.mRecord == "record:gold_001")
                received += state.mStack->mCount;
        }
        require(received == 110, "The NPC did not receive the bribes");
        require(actor->mMechanics.at("Progress").contains("Speechcraft"), "Persuasion did not train Speechcraft");
    }

    void verifyPersuasionOutcomes()
    {
        using C = ESM::DialogueCondition;
        auto content = arena();
        content->mScripts.mScripts.emplace("test", "begin test\nend test\n");
        auto& catalog = content->mInventory;
        auto& npc = catalog.mPlaced.front();
        npc.mMorrowind = MorrowindActor{ .mBaseDisposition = 50 };
        npc.mPosition = { 70, 0, 0 };
        npc.mAttributes["Fight"] = 95.;
        catalog.mCombatStats[npc.mRecord]["Speed"] = 40.;
        catalog.mRecords["record:player"].mMorrowind.emplace();
        catalog.mActors["record:player"].mSkills["Speechcraft"] = 100;
        catalog.mRecords["record:gold_001"] = { .mKind = Kind::Miscellaneous, .mName = "Gold",
            .mRecord = "record:gold_001", .mStack = ItemStack{} };
        catalog.mContents["record:player"].mEntries.push_back({ "record:gold_001", 1000 });
        auto& greeting = content->mDialogues[ESM::RefId::stringRefId("Greeting 1")];
        greeting.mType = ESM::Dialogue::Greeting;
        greeting.mInfo.emplace_back().mResponse = "Hello";
        for (const auto* topic : { "Bribe Fail", "Bribe Success", "Taunt Success" })
        {
            auto& response = content->mDialogues[ESM::RefId::stringRefId(topic)];
            response.mType = ESM::Dialogue::Persuasion;
            auto& info = response.mInfo.emplace_back();
            info.mResponse = topic;
            if (info.mResponse == "Taunt Success")
            {
                info.mSelects = { { .mValue = 1, .mFunction = C::Function_ShouldAttack, .mComparison = C::Comp_Eq } };
                info.mResultScript = "Goodbye";
            }
        }
        WorldSession world({}, DoorState{ 502 }, {}, std::make_shared<Bundle>(), {}, content);
        world.startObjects();
        auto& graph = *world.graph();
        // Force both bribe outcomes regardless of the random roll.
        graph.mGameSettings["iperminchance"] = -1.;
        graph.mGameSettings["fbribe10mod"] = -1000.;
        graph.mGameSettings["fbribe1000mod"] = 1000.;
        graph.mGameSettings["fperdierollmult"] = 0.;
        graph.mGameSettings["iperminchange"] = 5.;
        SessionScripts scripts(world);
        const auto id = world.createCharacter(AccountId::generate(), "Visitor")->mActor.mId;
        world.addPlayer(world.players().at(id));
        const auto actor = graph.find("actor:" + std::to_string(id));
        const auto speaker = graph.find("500");
        graph.mActiveCells.insert(actor->mState.mParent);
        const auto& page = graph.find("player:" + std::to_string(id))->mState.mInteraction;
        world.activate(id, { 500, 0, 1 }, scripts.activation());
        const auto choose = [&](std::uint8_t index) {
            require(page.has_value(), "Persuasion ended the conversation");
            world.updateInteraction(id, InteractionChoice{ page->mRevision, index });
        };
        choose(1);
        choose(5);
        require(page && page->mText == "Bribe Fail", "Failed bribe did not use its INFO");
        choose(1);
        require(page && page->mData.at("Gold") == Value(1000.), "Failed bribe took the player's gold");
        choose(7);
        require(page && page->mText == "Bribe Success", "Large bribe did not use its INFO");
        choose(1);
        require(page && page->mData.at("Gold") == Value(0.), "Large bribe did not consume the full stack");
        choose(4);
        require(page && page->mText == "Taunt Success" && page->mData.at("Finished") == Value(true),
            "Provoked NPC did not execute the hostile taunt response");
        scripts.step(0.05);
        require(!speaker->mState.mAttributes.contains("CombatTarget"), "NPC attacked before Goodbye");
        choose(1);
        for (int i = 0; i < 8; ++i)
            scripts.step(0.05);
        require(!page && speaker->mState.mAttributes.at("CombatTarget") == Value(actor->mState.mId),
            "NPC did not attack the player who provoked them");
    }

    void verifyCombatFacing()
    {
        auto content = arena();
        addVoice(*content, "attack");
        auto& guard = content->mInventory.mPlaced.front();
        guard.mPosition = { 70, 0, 0 };
        guard.mRotation.mZ = east;
        guard.mMorrowind = MorrowindActor{ .mRace = "Imperial" };
        guard.mAttributes["Fight"] = 100.;
        guard.mAttributes["FortifyAttack"] = 200.;
        guard.mAttributes.erase("Scripted");
        WorldSession world({}, DoorState{ 502 }, {}, std::make_shared<Bundle>(), {}, content);
        world.startObjects();
        auto& graph = *world.graph();
        graph.mGameSettings["ivoiceattackodds"] = 100.;
        SessionScripts scripts(world);
        const auto id = world.createCharacter(AccountId::generate(), "Target")->mActor.mId;
        world.addPlayer(world.players().at(id));
        const auto player = graph.find("actor:" + std::to_string(id));
        const auto npc = graph.find("500");
        graph.mActiveCells.insert(player->mState.mParent);
        const auto& attrs = npc->mState.mAttributes;
        bool turned = false;
        for (int i = 0; i < 180 && !attrs.contains("AttackPhase"); ++i)
        {
            scripts.step(1. / 60);
            const float yaw = npc->mState.mRotation.mZ;
            if (attrs.contains("AttackPhase"))
                require(std::abs(yaw + east) <= 0.053f, "NPC started an attack before facing the target");
            else if (yaw != east)
                turned = true;
        }
        require(turned && attrs.contains("AttackPhase"), "NPC failed to turn in place and attack");
        require(countVoices(graph, "attack") == 1, "Expected one attack line with subtitles");
        for (int i = 0; i < 60 && attrs.at("AttackPhase") != Value(std::string("Strike")); ++i)
            scripts.step(1. / 60);
        require(attrs.at("AttackPhase") == Value(std::string("Strike")), "Missing strike phase");
        // Cross behind the guard after the swing has been committed.
        player->mState.mPosition.mX = 140;
        for (int i = 0; i < 20 && attrs.at("AttackPhase") == Value(std::string("Strike")); ++i)
            scripts.step(1. / 60);
        require(attrs.at("AttackPhase") == Value(std::string("Recovery"))
                && !player->mState.mAttributes.contains("CombatEvent"),
            "A committed swing tracked the target behind the attacker");
        for (int i = 0; i < 180 && !player->mState.mAttributes.contains("CombatEvent"); ++i)
            scripts.step(1. / 60);
        require(player->mState.mAttributes.contains("CombatEvent")
                && player->mState.mAttributes.at("CombatEvent") == Value(std::string("Hit"))
                && std::abs(npc->mState.mRotation.mZ - east) <= 0.053f,
            "NPC failed to face and hit the target on its next swing");
    }

    enum class ArrestOutcome
    {
        Pay,
        Jail,
        ScriptedJail,
        InterruptedJail,
        ReconnectedJail,
        Resist,
        ScriptedResist
    };

    auto arrestScene()
    {
        auto content = arena();
        auto& catalog = content->mInventory;
        auto& civilian = catalog.mPlaced.front();
        civilian.mPosition = { 50, 0, 0 };
        civilian.mAttributes.erase("Scripted");
        civilian.mMorrowind = MorrowindActor{ .mClass = "Commoner", .mBaseDisposition = 50 };

        ObjectState witness{ .mId = "503", .mKind = Kind::NPC, .mName = "Guard", .mParent = "cell:Arena",
            .mRecord = "record:guard", .mPosition = { 0, 70, 0 }, .mNetworkId = 503 };
        witness.mMorrowind = MorrowindActor{ .mClass = "Guard", .mBaseDisposition = 50 };
        catalog.mRecords[witness.mRecord] = witness;
        catalog.mCombatStats[witness.mRecord]["Alarm"] = 100.;
        catalog.mPlaced.push_back(witness);
        catalog.mRecords["record:gold_001"] = { .mKind = Kind::Miscellaneous, .mName = "Gold",
            .mRecord = "record:gold_001", .mStack = ItemStack{} };
        return content;
    }

    void verifyJailReport(const std::string& skill, int base, const std::string& expected)
    {
        auto content = arena();
        content->mInventory.mActors["record:player"].mSkills = { { skill, base } };
        auto bundle = std::make_shared<Bundle>();
        bundle->mSources.push_back({ ScriptKind::Server, "jail.v2.lua", R"(
            local services = Numidium.Services
            services.TimeService:Delay(0.05, function()
                assert(services.CombatService:ServeJail(services.PlayerService:GetPlayers()[1].Actor, 3))
            end)
        )", "test" });
        WorldSession world({}, DoorState{ 502 }, {}, bundle, {}, content);
        world.startObjects();
        SessionScripts scripts(world, SessionMode::Private);
        const auto id = world.createCharacter(AccountId::generate(), "Prisoner")->mActor.mId;
        world.addPlayer(world.players().at(id));
        scripts.step(0.1);
        const auto& events = world.graph()->mReplication.mOutgoing;
        const auto report = std::ranges::find(events, "Numidium.JailServed", &RemoteMessage::mName);
        require(report != events.end() && report->mPlayer == "player:" + std::to_string(id)
                && std::get<double>(report->mArguments.at(0)) == 3
                && std::get<std::string>(report->mArguments.at(1)) == expected,
            "Jail did not summarize actual skill changes across repeated rolls");
    }

    void verifyCivilianArrest(SessionMode mode, ArrestOutcome outcome)
    {
        auto content = arrestScene();
        auto& catalog = content->mInventory;
        const bool canPay = outcome == ArrestOutcome::Pay;
        const bool scriptedJail = outcome == ArrestOutcome::ScriptedJail || outcome == ArrestOutcome::InterruptedJail
            || outcome == ArrestOutcome::ReconnectedJail;
        catalog.mContents["record:player"].mEntries.push_back({ "record:gold_001", canPay ? 40u : 39u });
        if (outcome == ArrestOutcome::ScriptedResist || scriptedJail)
        {
            using C = ESM::DialogueCondition;
            addVoice(*content, "attack");
            catalog.mPlaced.back().mMorrowind->mRace = "Imperial";
            catalog.mRecords["record:player"].mMorrowind.emplace();
            auto& greeting = content->mDialogues[ESM::RefId::stringRefId("Greeting 1")];
            greeting.mType = ESM::Dialogue::Greeting;
            auto& jail = greeting.mInfo.emplace_back();
            jail.mActor = ESM::RefId::stringRefId("guard");
            jail.mSelects = { { .mValue = 1, .mFunction = C::Function_Choice, .mComparison = C::Comp_Eq } };
            jail.mResponse = "Serve your sentence.";
            jail.mResultScript = "GotoJail\nGoodbye";
            auto& resist = greeting.mInfo.emplace_back();
            resist.mActor = ESM::RefId::stringRefId("guard");
            resist.mSelects = { { .mValue = 2, .mFunction = C::Function_Choice, .mComparison = C::Comp_Eq } };
            resist.mResponse = "Outlaw!";
            resist.mResultScript = "StartCombat Player\nGoodbye";
            auto& arrest = greeting.mInfo.emplace_back();
            arrest.mActor = ESM::RefId::stringRefId("guard");
            arrest.mResponse = "Halt";
            arrest.mResultScript = "Choice \"Go to jail\" 1 \"Resist arrest\" 2";
        }

        WorldSession world({}, DoorState{ 502 }, {}, std::make_shared<Bundle>(), {}, content);
        world.startObjects();
        auto& graph = *world.graph();
        SessionScripts scripts(world, mode);
        const auto account = AccountId::generate();
        const auto id = world.createCharacter(account, "Offender")->mActor.mId;
        world.addPlayer(world.players().at(id));
        const auto actor = graph.find("actor:" + std::to_string(id));
        const auto player = graph.find("player:" + std::to_string(id));
        const auto guard = graph.find("503");
        graph.mActiveCells.insert(actor->mState.mParent);
        actor->mState.mRotation.mZ = east;
        graph.setAttribute(actor, "FortifyAttack", 200., true);
        scripts.step(0.05);
        graph.mCombatInputs.emplace_back(actor, CombatRequest{ 1, CombatAction::Attack, {} });
        for (int i = 0; i < 16; ++i)
            scripts.step(0.05);

        require(actor->mState.mAttributes.at("CombatTarget") == Value(std::string("500"))
                && guard->mPrivate.contains("Pursuing"),
            "Civilian assault did not trigger combat and a separate guard pursuit");
        require(!graph.mCanInteract(actor, graph.find("501")), "Arrest allowed unrelated interactions during combat");
        world.updateInteraction(id, {});
        const auto& page = player->mState.mInteraction;
        require(page && page->mTarget == guard->mState.mId && page->mOptions.size() == (canPay ? 3 : 2)
                && page->mOptions.front().starts_with(canPay ? "Pay" : "Go to jail"),
            "Combat with a civilian prevented the pursuing guard from opening arrest dialogue");
        const auto revision = page->mRevision;
        world.updateInteraction(id, {});
        require(page && page->mRevision == revision, "Civilian combat interrupted the arrest choices");
        if (scriptedJail)
        {
            graph.mMarkerContainer = [](const auto&, auto, auto, Destination& marker) -> ObjectPtr {
                marker = { "Fort", { 1, 2, 3 }, 1.5f };
                return {};
            };
            ObjectPtr released;
            int trips = 0;
            graph.mTravel = [&](const ObjectPtr& source, const Destination& destination) {
                ++trips;
                if (destination.mCell == "Fort" && destination.mPosition == Point{ 1, 2, 3 } && destination.mYaw == 1.5f)
                    released = source;
                return released != nullptr;
            };
            const auto clock = graph.find("simulation");
            // Stop natural clock advancement while the server continues to process the pending page.
            graph.setAttribute(clock, "TimeScale", 0., true);
            scripts.step(.25);
            const auto elapsed = number(clock, "Elapsed");
            world.updateInteraction(id, InteractionChoice{ revision, 1 });
            if (mode == SessionMode::Private)
                scripts.stepPaused(.25);
            else
                scripts.step(.25);
            world.updateInteraction(id, {});
            require(page && page->mText == "Serve your sentence." && page->mOptions == std::vector<std::string>{ "Goodbye" }
                    && page->canClose() && number(actor, "Bounty") == 0 && !guard->mPrivate.contains("Pursuing")
                    && actor->mMechanics.contains("JailSentence") && trips == 0 && number(clock, "Elapsed") == elapsed,
                "Jail skipped Goodbye or failed to settle the crime immediately");
            auto prisoner = actor;
            const auto& events = graph.mReplication.mOutgoing;
            require(std::ranges::none_of(events, [](const auto& event) { return event.mName == "Numidium.JailServed"; }),
                "Jail progress appeared before Goodbye");
            if (outcome == ArrestOutcome::ReconnectedJail)
            {
                auto db = Persistence::openDatabase(":memory:");
                Persistence::Store store(*db);
                store.createSchema();
                restoreInventories(store, world);
                const auto character = world.players().at(id).mCharacter;
                writePlayer(store, world, world.players().at(id));
                world.inventory().leave(actor->mState.mId);
                world.removePlayer(id);
                graph.removePlayer(player->mState.mId);
                scripts.dispatchWorldEvents();
                require(trips == 0, "Jail teleported an offline player");
                const auto* returning = world.selectCharacter(account, character);
                require(returning != nullptr, "Could not rejoin after accepting jail");
                world.addPlayer(*returning, false);
                require(restoreCharacterInventory(store, world, *returning), "Could not restore prisoner");
                prisoner = graph.find("actor:" + std::to_string(returning->mActor.mId));
            }
            else if (outcome == ArrestOutcome::InterruptedJail)
            {
                graph.remove(guard->mState.mId);
                world.updateInteraction(id, {});
            }
            else
                world.updateInteraction(id, InteractionChoice{ page->mRevision, 1 });

            scripts.dispatchWorldEvents();
            scripts.dispatchWorldEvents();
            require(trips == 1 && released == prisoner && !prisoner->mMechanics.contains("JailSentence"),
                "Closing the arrest did not serve exactly one saved sentence");
            require(std::abs(number(clock, "Elapsed") - elapsed - (mode == SessionMode::Private ? 86400 : 0)) < .01,
                "Jail advanced the wrong session clock");
            const auto& bag = graph.find("inventory:" + prisoner->mState.mId)->mPrivate;
            double changes = 0;
            for (const auto& [key, value] : bag)
                if (key.starts_with("Skill:"))
                    changes += std::get<double>(value);
            require(changes == -1, "Jail did not apply one day's skill change");
            const auto report = std::ranges::find(events, "Numidium.JailServed", &RemoteMessage::mName);
            require(std::ranges::count(events, "Numidium.JailServed", &RemoteMessage::mName) == 1
                    && report->mPlayer == "player:" + std::to_string(prisoner->mState.mNetworkId)
                    && std::get<double>(report->mArguments.at(0)) == 1
                    && !std::get<std::string>(report->mArguments.at(1)).empty(),
                "Expected one private release report when the arrest ended");
            return;
        }
        if (outcome == ArrestOutcome::ScriptedResist)
        {
            world.updateInteraction(id, InteractionChoice{ revision, 2 });
            world.updateInteraction(id, {});
            require(page && page->mText == "Outlaw!" && page->mOptions.size() == 1
                    && page->mOptions.front() == "Goodbye" && page->canClose(),
                "StartCombat interrupted the scripted Goodbye");
            require(countVoices(graph, "attack") == 1, "Expected one guard challenge with its subtitle");
            world.updateInteraction(id, InteractionChoice{ page->mRevision, 1 });
            require(!page && !graph.mCanInteract(actor, guard)
                    && guard->mState.mAttributes.at("CombatTarget") == Value(actor->mState.mId),
                "Goodbye allowed further interaction with the hostile guard");
            return;
        }
        if (outcome == ArrestOutcome::Resist)
        {
            world.updateInteraction(id, InteractionChoice{ revision, 2 });
            require(!page && guard->mState.mAttributes.at("CombatTarget") == Value(actor->mState.mId),
                "The guard did not respond to resisting arrest during civilian combat");
            return;
        }

        world.updateInteraction(id, InteractionChoice{ revision, 1 });
        require(!page && number(actor, "Bounty") == 0 && !guard->mPrivate.contains("Pursuing"),
            "Settling the assault did not end the pursuit");
        const auto victim = graph.find("500");
        for (int i = 0; i < 40; ++i)
        {
            for (const auto& participant : { actor, victim })
            {
                const auto& state = participant->mState.mAttributes;
                require(!state.contains("CombatTarget") && !state.contains("AttackPhase")
                        && state.at("InCombat") == Value(false),
                    "The civilian or offender continued combat after settling the assault");
            }
            scripts.step(0.05);
        }
    }

    void verifyConcurrentArrests(bool disconnectFirst)
    {
        using C = ESM::DialogueCondition;
        auto content = arrestScene();
        auto& catalog = content->mInventory;
        catalog.mContents["record:player"].mEntries.push_back({ "record:gold_001", 40 });
        catalog.mRecords["record:player"].mMorrowind.emplace();
        catalog.mPlaced.front().mPosition = { 0, 0, 0 };
        catalog.mPlaced.front().mAttributes["PlayerFightingDisabled"] = true;
        content->mScripts.mScripts.emplace("test", "begin test\nend test\n");

        auto& greeting = content->mDialogues[ESM::RefId::stringRefId("Greeting 1")];
        greeting.mType = ESM::Dialogue::Greeting;
        auto& paid = greeting.mInfo.emplace_back();
        paid.mActor = ESM::RefId::stringRefId("guard");
        paid.mSelects = { { .mValue = 1, .mFunction = C::Function_Choice, .mComparison = C::Comp_Eq } };
        paid.mResponse = "Paid";
        paid.mResultScript = "player->RemoveItem gold_001 40\nSetPCCrimeLevel 0\nPayFine";
        auto& arrest = greeting.mInfo.emplace_back();
        arrest.mActor = ESM::RefId::stringRefId("guard");
        arrest.mSelects = { { .mValue = 1, .mFunction = C::Function_Alarmed, .mComparison = C::Comp_Eq } };
        arrest.mResponse = "Halt";
        arrest.mResultScript = "Choice \"Pay\" 1";
        auto& victim = greeting.mInfo.emplace_back();
        victim.mActor = ESM::RefId::stringRefId("target");
        victim.mSelects = {
            { .mValue = 1, .mFunction = C::Function_Attacked, .mComparison = C::Comp_Eq },
            { .mValue = 1, .mFunction = C::Function_Alarmed, .mComparison = C::Comp_Eq },
            { .mValue = 1, .mFunction = C::Function_ShouldAttack, .mComparison = C::Comp_Eq },
        };
        victim.mResponse = "Offender";
        victim.mResultScript = "if ( GetAttacked == 0 )\nplayer->ModReputation 1\nendif";
        auto& peaceful = greeting.mInfo.emplace_back();
        peaceful.mResponse = "Peaceful";
        peaceful.mSelects = {
            { .mValue = 0, .mFunction = C::Function_Attacked, .mComparison = C::Comp_Eq },
            { .mValue = 0, .mFunction = C::Function_Alarmed, .mComparison = C::Comp_Eq },
            { .mValue = 0, .mFunction = C::Function_ShouldAttack, .mComparison = C::Comp_Eq },
        };
        peaceful.mResultScript = "if ( GetAttacked == 1 )\nplayer->ModReputation 1\nendif";

        WorldSession world({}, DoorState{ 502 }, {}, std::make_shared<Bundle>(), {}, content);
        world.startObjects();
        SessionScripts scripts(world, SessionMode::Multiplayer);
        auto& graph = *world.graph();
        const auto addPlayer = [&](const char* name, float x, float yaw) {
            const auto id = world.createCharacter(AccountId::generate(), name)->mActor.mId;
            world.addPlayer(world.players().at(id));
            const auto actor = graph.find("actor:" + std::to_string(id));
            actor->mState.mPosition = { x, 0, 0 };
            actor->mState.mRotation.mZ = yaw;
            graph.setAttribute(actor, "FortifyAttack", 200., true);
            return id;
        };
        const auto firstId = addPlayer("First", -50, east);
        const auto secondId = addPlayer("Second", 50, -east);
        const auto first = graph.find("actor:" + std::to_string(firstId));
        const auto second = graph.find("actor:" + std::to_string(secondId));
        const auto guard = graph.find("503");
        const auto civilian = graph.find("500");
        graph.mActiveCells.insert(first->mState.mParent);
        scripts.step(0.05);

        const auto punch = [&](const ObjectPtr& actor) {
            graph.mCombatInputs.emplace_back(actor, CombatRequest{ 1, CombatAction::Attack, {} });
            for (int i = 0; i < 16; ++i)
                scripts.step(0.05);
        };
        // Probe the ESM filters directly, bypassing the usual ban on talking to a fighting NPC.
        const auto checkGreeting = [&](const ObjectPtr& actor, std::string_view expected) {
            const auto page = graph.mInteract(actor, civilian, -1);
            require(page && page->mText == expected, "The victim confused the two players' crime histories");
            require(!actor->mMechanics.contains("Reputation"), "MWScript GetAttacked disagreed with the dialogue filter");
        };
        punch(first);
        checkGreeting(second, "Peaceful");
        punch(second);
        require(number(first, "Bounty") == 40 && number(second, "Bounty") == 40,
            "Both players must be charged for assaulting the same civilian");
        checkGreeting(first, "Offender");
        checkGreeting(second, "Offender");
        require(!graph.mCanInteract(second, guard), "A queued offender could interrupt the first arrest");

        const auto resolve = [&](auto id, bool disconnect) {
            world.updateInteraction(id, {});
            const auto player = "player:" + std::to_string(id);
            const auto& page = graph.find(player)->mState.mInteraction;
            require(page && page->mText == "Halt", "Guard did not confront the expected offender");
            if (disconnect)
            {
                world.removePlayer(id);
                graph.removePlayer(player);
                return;
            }
            world.updateInteraction(id, InteractionChoice{ page->mRevision, 1 });
            require(page && page->mText == "Paid", "Guard did not accept the fine");
            for (int i = 0; i < 6; ++i)
                scripts.step(0.05);
            require(!guard->mPrivate.contains("Pursuing"), "The next arrest interrupted the payment dialogue");
            world.updateInteraction(id, InteractionChoice{ page->mRevision, 0 });
        };
        resolve(firstId, disconnectFirst);
        for (int i = 0; i < 12; ++i)
            scripts.step(0.05);
        require(number(second, "Bounty") == 40
                && guard->mPrivate.at("Pursuing") == Value(second->mState.mId)
                && civilian->mState.mAttributes.at("CombatTarget") == Value(second->mState.mId),
            "Ending one arrest cleared the other player's assault or prevented the next pursuit");
        if (!disconnectFirst)
        {
            require(number(first, "Bounty") == 0, "The first player's fine was not cleared");
            checkGreeting(first, "Peaceful");
        }
        checkGreeting(second, "Offender");
        resolve(secondId, false);
        checkGreeting(second, "Peaceful");
        require(number(second, "Bounty") == 0 && !guard->mPrivate.contains("Pursuing")
                && !civilian->mState.mAttributes.contains("CombatTarget"),
            "The second offender remained wanted after payment");
    }

    void verifyGuardAssault(SessionMode mode)
    {
        auto content = arena();
        auto& target = content->mInventory.mPlaced.front();
        target.mPosition = { 50, 0, 0 };
        target.mAttributes.erase("Scripted");
        target.mMorrowind = MorrowindActor{ .mClass = "Guard", .mBaseDisposition = 50 };
        content->mInventory.mCombatStats[target.mRecord]["Alarm"] = 100.;

        WorldSession world({}, DoorState{ 502 }, {}, std::make_shared<Bundle>(), {}, content);
        world.startObjects();
        auto& graph = *world.graph();
        graph.mGameSettings["icrimeattack"] = 37.;
        graph.mGameSettings["fminhandtohandmult"] = 0.1;
        graph.mGameSettings["fmaxhandtohandmult"] = 0.1;
        SessionScripts scripts(world, mode);
        const auto id = world.createCharacter(AccountId::generate(), "Offender")->mActor.mId;
        world.addPlayer(world.players().at(id));
        const auto actor = graph.find("actor:" + std::to_string(id));
        const auto player = graph.find("player:" + std::to_string(id));
        const auto guard = graph.find("500");
        graph.mActiveCells.insert(actor->mState.mParent);
        actor->mState.mRotation.mZ = east;
        graph.setAttribute(actor, "FortifyAttack", 200., true);
        scripts.step(0.05);

        const auto punch = [&](unsigned sequence) {
            graph.mCombatInputs.emplace_back(actor, CombatRequest{ sequence, CombatAction::Attack, {} });
            for (int i = 0; i < 16; ++i)
                scripts.step(0.05);
        };
        punch(1);
        require(number(actor, "Bounty") == 37 && guard->mPrivate.contains("Pursuing")
                && !guard->mState.mAttributes.contains("CombatTarget") && !actor->mState.mAttributes.contains("CombatTarget"),
            "An assaulted guard should pursue the player before resorting to combat");
        require(std::get<double>(guard->mPrivate.at("Fatigue")) < number(guard, "MaxFatigue"),
            "Pursuit prevented the punch from landing");
        punch(2);
        require(number(actor, "Bounty") == 37 && !guard->mState.mAttributes.contains("CombatTarget"),
            "A second hit during pursuit interrupted the arrest or added a duplicate assault charge");

        world.updateInteraction(id, {});
        const auto& page = player->mState.mInteraction;
        require(page && page->mOptions.size() == 2, "Assault failed to open the guard's arrest dialogue");
        world.updateInteraction(id, InteractionChoice{ page->mRevision, 2 });
        require(!guard->mPrivate.contains("Pursuing")
                && guard->mState.mAttributes.at("CombatTarget") == Value(actor->mState.mId),
            "Resisting arrest did not transition the guard to combat");
        punch(3);
        require(number(actor, "Bounty") == 37, "Fighting an already hostile guard added an assault charge");
    }

    void verifyAssaultWitness()
    {
        auto content = arena();
        auto& catalog = content->mInventory;
        catalog.mMagic["spell:bolt"] = { 0, 5, { { "DamageHealth", {}, 2, 0, 0, 7, 7 } } };
        catalog.mPlaced.push_back({ .mId = "503", .mKind = Kind::NPC, .mName = "Guard", .mParent = "cell:Arena",
            .mRecord = "record:guard", .mPosition = { 0, 150, 0 }, .mNetworkId = 503,
            .mMorrowind = MorrowindActor{ .mClass = "guard" } });
        catalog.mCombatStats["record:guard"]["Alarm"] = 100.;

        WorldSession world({}, DoorState{ 502 }, {}, std::make_shared<Bundle>(), {}, content);
        world.startObjects();
        auto& graph = *world.graph();
        SessionScripts scripts(world);
        const auto id = world.createCharacter(AccountId::generate(), "Mage")->mActor.mId;
        world.addPlayer(world.players().at(id));
        const auto actor = graph.find("actor:" + std::to_string(id));
        const auto victim = graph.find("500");
        const auto guard = graph.find("503");
        graph.mActiveCells.insert(actor->mState.mParent);
        actor->mState.mRotation.mZ = east;
        graph.mCombatInputs.emplace_back(actor, CombatRequest{ 1, CombatAction::Cast, "bolt" });
        for (int i = 0; i < 30; ++i)
            scripts.step(0.05);
        require(number(victim, "Health") == 93 && victim->mState.mAttributes.contains("CombatTarget"),
            "An assaulted civilian should still take damage and defend themselves");
        require(number(actor, "Bounty") == 40 && guard->mPrivate.contains("Pursuing")
                && !guard->mState.mAttributes.contains("CombatTarget"),
            "A nearby guard failed to pursue the attacker after a harmful spell");
    }

    void verifySneakAttack()
    {
        auto content = arena();
        auto& target = content->mInventory.mPlaced.front();
        target.mPosition = { 50, 0, 0 };
        target.mAttributes.erase("Scripted");
        target.mAttributes["Fight"] = 100.;
        target.mAttributes["PlayerFightingDisabled"] = true; // Prevent a counterattack during the second swing.
        target.mAttributes["Sanctuary"] = 1000.;
        target.mMorrowind = MorrowindActor{ .mRace = "Imperial" };
        addVoice(*content, "hit");
        WorldSession world({}, DoorState{ 502 }, {}, std::make_shared<Bundle>(), {}, content);
        world.startObjects();
        auto& graph = *world.graph();
        graph.mGameSettings["fminhandtohandmult"] = 0.1;
        graph.mGameSettings["fmaxhandtohandmult"] = 0.1;
        graph.mGameSettings["fcombatcriticalstrikemult"] = 3.;
        graph.mGameSettings["ivoicehitodds"] = 100.;
        SessionScripts scripts(world);
        const auto id = world.createCharacter(AccountId::generate(), "Rogue")->mActor.mId;
        world.addPlayer(world.players().at(id));
        const auto actor = graph.find("actor:" + std::to_string(id));
        const auto npc = graph.find("500");
        graph.mActiveCells.insert(actor->mState.mParent);
        actor->mState.mRotation.mZ = east;
        graph.setAttribute(actor, "Sneaking", true, true);
        graph.setAttribute(actor, "Sneak", 1000., true);
        graph.setAttribute(actor, "FortifyAttack", 200., true);
        const auto advance = [&] {
            for (int i = 0; i < 15; ++i)
                scripts.step(0.05);
        };

        advance();
        require(!npc->mState.mAttributes.contains("CombatTarget"), "Hostile NPC spotted a concealed player");
        graph.mCombatInputs.emplace_back(actor, CombatRequest{ 1, CombatAction::Attack, {} });
        advance();
        const auto outcomes = [&](std::string_view kind) {
            return std::ranges::count_if(graph.mReplication.mOutgoing, [&](const auto& event) {
                return event.mName == "Numidium.CombatOutcome" && event.mPlayer == "player:" + std::to_string(id)
                    && event.mArguments.size() == 3 && std::get<LuaV2::EventObject>(event.mArguments[0]).mId == "500"
                    && std::get<std::string>(event.mArguments[1]) == kind
                    && std::get<double>(event.mArguments[2]) == 100;
            });
        };
        require(outcomes("Hit") == 1, "An unarmed hit should report the target's unchanged health to the attacker");
        const auto criticals = [&] {
            const auto& events = graph.mReplication.mOutgoing;
            return std::count_if(events.begin(), events.end(), [&](const auto& event) {
                return event.mName == "Numidium.Notification" && event.mPlayer == "player:" + std::to_string(id)
                    && std::get<std::string>(event.mArguments.at(0)) == "#{sTargetCriticalStrike}";
            });
        };
        require(countSounds(graph, "Weapon Swish") == 1 && countSounds(graph, "Hand To Hand Hit")
                    + countSounds(graph, "Hand To Hand Hit 2") == 1,
            "Expected one swish and one punch impact");
        require(countVoices(graph, "hit") == 1, "Damaging a conscious NPC did not trigger a hit line");
        require(criticals() == 1, "Critical strike notification was not sent to the attacker");
        require(std::get<double>(npc->mPrivate.at("Fatigue")) < 72,
            "First strike against an unaware opponent did not bypass evasion and apply critical damage");
        graph.mCombatInputs.emplace_back(actor, CombatRequest{ 2, CombatAction::Attack, {} });
        advance();
        require(countSounds(graph, "Weapon Swish") == 2 && countSounds(graph, "miss") == 1,
            "A player miss should play both the swing and the miss");
        require(outcomes("Miss") == 1, "Missing an actor should refresh its health bar");
        require(countVoices(graph, "hit") == 1, "A miss triggered another hit line");
        require(criticals() == 1 && npc->mState.mAttributes.at("CombatEvent") == Value(std::string("Miss")),
            "An opponent already in combat lost its evasion");
    }

    void verifyWeaponResistance(double flags, std::string enchantment, bool resisted, bool miss = false)
    {
        auto content = arena();
        auto& catalog = content->mInventory;
        auto& target = catalog.mPlaced.front();
        target.mKind = Kind::Creature;
        target.mMorrowind.emplace();
        target.mPosition = { 50, 0, 0 };
        target.mAttributes["PlayerFightingDisabled"] = true;
        catalog.mRecords[target.mRecord] = target;
        catalog.mRecords["record:blade"] = { .mKind = Kind::Weapon, .mRecord = "record:blade",
            .mStack = ItemStack{ .mLegacy = { .mCondition = 100, .mType = 1 } } };
        catalog.mCombatStats["record:blade"] = { { "Type", 1. }, { "Condition", 100. }, { "Min", 10. }, { "Max", 10. } };
        catalog.mContents["record:player"].mEntries = { { "record:blade", 1 } };

        auto records = std::make_shared<RecordCatalog>();
        records->insert({ &MorrowindRecords::Weapon, "blade", {}, {},
            { { "Flags", flags }, { "EnchantmentId", std::move(enchantment) } } });
        records->insert({ &MorrowindRecords::Creature, "target", {}, {}, {},
            { { "Spells", { std::string("immunity") } } } });
        records->insert({ &MorrowindRecords::Spell, "immunity", {}, {}, { { "Type", 1. } }, {},
            { { "Effects", { { { "EffectId", std::string("ResistNormalWeapons") }, { "Min", 100. } } } } } });
        auto scripts = std::make_shared<Bundle>();
        scripts->mRecords = records;
        WorldSession world({}, DoorState{ 502 }, {}, scripts, {}, content);
        world.startObjects();
        SessionScripts runtime(world, SessionMode::Private);
        const auto* player = world.createCharacter(AccountId::generate(), "Fighter");
        world.addPlayer(*player);
        auto& graph = *world.graph();
        const auto fighter = graph.find("actor:" + std::to_string(player->mActor.mId));
        fighter->mState.mRotation.mZ = east;
        graph.setAttribute(fighter, miss ? "Blind" : "FortifyAttack", 500., true);
        const auto blade = graph.find("stack:1");
        require(blade && world.inventory().execute(fighter->mState.mId, { .mAction = InventoryAction::Equip,
            .mTarget = blade->mState.mId, .mSlot = "CarriedRight", .mRevision = blade->mState.mRevision }, true),
            "Could not equip resistance test weapon");
        graph.mCombatInputs.emplace_back(fighter, CombatRequest{ 1, CombatAction::Attack, {} });
        for (int i = 0; i < 20; ++i)
            runtime.step(0.05);
        const auto creature = graph.find("500");
        require(number(creature, "ResistNormalWeapons") == 100 && number(creature, "CombatRevision") > 0,
            "Creature did not receive its ability or the weapon hit");
        require((number(creature, "Health") == 100) == (resisted || miss), "Incorrect normal weapon resistance");
        if (miss)
            require(std::get<std::string>(creature->mState.mAttributes.at("CombatEvent")) == "Miss",
                "Expected a failed melee hit roll");
        const auto& events = graph.mReplication.mOutgoing;
        const auto warnings = std::count_if(events.begin(), events.end(), [&](const auto& event) {
            return event.mName == "Numidium.Notification"
                && event.mPlayer == "player:" + std::to_string(player->mActor.mId)
                && std::get<std::string>(event.mArguments.at(0)) == "#{sMagicTargetResistsWeapons}";
        });
        require(warnings == (resisted ? 1 : 0), "Incorrect immunity warning count for attacking player");
    }

    void verifyCombatDecisions(SessionMode mode)
    {
        auto content = arena();
        auto& catalog = content->mInventory;
        auto& npc = catalog.mPlaced.front();
        npc.mPosition = { 70, 0, 0 };
        npc.mRotation.mZ = -east;
        npc.mAttributes = { { "Fight", 100. }, { "Health", 5. }, { "FortifyAttack", 200. } };
        catalog.mRecords["record:blade"] = { .mKind = Kind::Weapon, .mRecord = "record:blade",
            .mStack = ItemStack{ .mLegacy = { .mCondition = 100, .mType = 1 } } };
        catalog.mRecords["record:worn"] = { .mKind = Kind::Weapon, .mRecord = "record:worn",
            .mStack = ItemStack{ .mLegacy = { .mCondition = 1, .mType = 1 } } };
        catalog.mCombatStats["record:blade"] = { { "Type", 1. }, { "Condition", 100. }, { "Min", 2. }, { "Max", 2. } };
        catalog.mCombatStats["record:worn"] = { { "Type", 1. }, { "Condition", 100. }, { "Min", 8. }, { "Max", 20. } };
        catalog.mMagic["record:medicine"].mEffects = { { "RestoreHealth", {}, 0, 0, 0, 90, 90 } };
        catalog.mContents[npc.mRecord].mEntries = { { "record:worn", 1 }, { "record:blade", 1 }, { "record:medicine", 1 } };

        WorldSession world({}, DoorState{ 502 }, {}, std::make_shared<Bundle>(), {}, content);
        world.startObjects();
        SessionScripts scripts(world, mode);
        const auto id = world.createCharacter(AccountId::generate(), "Target")->mActor.mId;
        world.addPlayer(world.players().at(id));
        auto& graph = *world.graph();
        const auto fighter = graph.find("500");
        graph.mActiveCells.insert(fighter->mState.mParent);
        for (int i = 0; i < 10; ++i)
            scripts.step(0.05);
        require(number(fighter, "Health") == 95 && !graph.equipped("500", "CarriedRight"),
            "Injured fighter did not prioritize healing and wait for the potion cooldown");
        for (int i = 0; i < 20; ++i)
            scripts.step(0.05);
        auto weapon = graph.equipped("500", "CarriedRight");
        require(weapon && weapon->mState.mRecord == "record:blade" && number(fighter, "Health") == 95,
            "AI failed to account for weapon condition or consumed the same potion twice");
        graph.setAttribute(fighter, "Flee", 100., true);
        for (int i = 0; i < 60; ++i)
            scripts.step(0.05);
        require(fighter->mState.mAttributes.at("Stance") == Value(std::string("Nothing"))
                && !fighter->mState.mAttributes.contains("AttackPhase"),
            "Fleeing actor continued to attack");
    }

    void verifyCombatScroll()
    {
        auto content = arena();
        auto& catalog = content->mInventory;
        auto& mage = catalog.mPlaced.front();
        mage.mPosition = { 70, 0, 0 };
        mage.mRotation.mZ = -east;
        mage.mAttributes = { { "Fight", 100. }, { "Silence", 100. } };
        catalog.mRecords["record:scroll"] = { .mKind = Kind::Book, .mName = "Scroll", .mRecord = "record:scroll",
            .mStack = ItemStack{} };
        catalog.mEnchantments["record:scroll"] = "scroll";
        catalog.mMagic["enchantment:scroll"] = { 0, 0, { { "DamageHealth", {}, 1, 0, 0, 9, 9 } } };
        catalog.mContents[mage.mRecord].mEntries = { { "record:scroll", 1 } };
        content->mLoadAnimationKeys = [](std::string_view) -> World::AnimationKeys {
            return { .mGroups = { { "spellcast", { { "unequip start", 1.f }, { "unequip stop", 1.5f } } } } };
        };
        WorldSession world({}, DoorState{ 502 }, {}, std::make_shared<Bundle>(), {}, content);
        world.startObjects();
        SessionScripts scripts(world);
        const auto id = world.createCharacter(AccountId::generate(), "Opponent")->mActor.mId;
        world.addPlayer(world.players().at(id));
        auto& graph = *world.graph();
        const auto actor = graph.find("actor:" + std::to_string(id));
        graph.mActiveCells.insert(actor->mState.mParent);
        for (int i = 0; i < 12; ++i)
            scripts.step(0.05);
        require(number(actor, "Health") == 91 && number(graph.find("500"), "Magicka") == 100,
            "Silenced actor failed to use a scroll");
        require(std::ranges::count_if(graph.mReplication.mOutgoing, [&](const auto& event) {
            return event.mName == "Numidium.Damage" && event.mPlayer == "player:" + std::to_string(id)
                && !std::get<bool>(event.mArguments.at(0));
        }) == 1, "Magic damage did not notify its victim with non-interrupting feedback");
        const auto& attrs = graph.find("500")->mState.mAttributes;
        for (int i = 0; i < 20 && attrs.at("Stance") == Value(std::string("Spell")); ++i)
            scripts.step(0.05);
        for (int i = 0; i < 8; ++i)
        {
            scripts.step(0.05);
            require(attrs.at("Stance") == Value(std::string("Nothing")) && !attrs.contains("AttackPhase"),
                "Mage attacked while putting away a spell");
        }
        for (int i = 0; i < 12; ++i)
            scripts.step(0.05);
        require(attrs.at("Stance") == Value(std::string("Weapon")),
            "AI did not switch back to melee after consuming its scroll");
    }

    void verifyCombatSummoning()
    {
        auto content = arena();
        auto& catalog = content->mInventory;
        auto& caster = catalog.mPlaced.front();
        caster.mMorrowind.emplace();
        caster.mAttributes = { { "Fight", 100. } };
        catalog.mActors[caster.mRecord].mSpells = { "conjure" };
        catalog.mRecords[caster.mRecord] = caster;
        catalog.mRecords["record:scamp"] = { .mKind = Kind::Creature, .mRecord = "record:scamp" };
        catalog.mRecords["record:dagger"] = { .mKind = Kind::Weapon, .mRecord = "record:dagger",
            .mStack = ItemStack{ .mLegacy = { .mCondition = 100, .mType = 0 } } };
        catalog.mCombatStats["record:dagger"] = { { "Type", 0. }, { "Condition", 100. }, { "Min", 1. }, { "Max", 5. } };
        catalog.mMagic["spell:conjure"] = { 0, 5,
            { { "SummonScamp", {}, 0, 0, 2, 1, 1 }, { "BoundDagger", {}, 0, 0, 2, 1, 1 } } };

        auto records = std::make_shared<RecordCatalog>();
        records->insert({ &MorrowindRecords::NPC, "target", {}, {}, {}, { { "Spells", { std::string("conjure") } } } });
        records->insert({ &MorrowindRecords::Creature, "scamp", {}, {}, { { "Flags", 64. } } });
        records->insert({ &MorrowindRecords::Weapon, "dagger", {}, {}, { { "Flags", 1. }, { "Type", 0. } } });
        records->insert({ &MorrowindRecords::GameSetting, "smagicscampid", {}, {}, { { "Value", std::string("scamp") } } });
        records->insert({ &MorrowindRecords::GameSetting, "smagicbounddaggerid", {}, {}, { { "Value", std::string("dagger") } } });
        records->insert({ &MorrowindRecords::Spell, "conjure", {}, {},
            { { "Type", 0. }, { "Cost", 5. }, { "Flags", 4. } }, {},
            { { "Effects", { { { "EffectId", std::string("SummonScamp") } },
                { { "EffectId", std::string("BoundDagger") } } } } } });
        auto bundle = std::make_shared<Bundle>();
        bundle->mRecords = records;
        WorldSession world({}, DoorState{ 502 }, {}, bundle, {}, content);
        world.startObjects();
        SessionScripts scripts(world);
        const auto id = world.createCharacter(AccountId::generate(), "Opponent")->mActor.mId;
        world.addPlayer(world.players().at(id));
        auto& graph = *world.graph();
        const auto mage = graph.find("500");
        graph.mActiveCells.insert(mage->mState.mParent);
        for (int i = 0; i < 28; ++i)
            scripts.step(0.05);
        require(number(mage, "Magicka") == 95, "AI failed to cast a self buff or cast it twice");
        const auto ally = graph.find(std::to_string(0xff000001u));
        const auto dagger = graph.equipped("500", "CarriedRight");
        require(ally && ally->mState.mAttributes.contains("CombatTarget"), "Summon did not assist its caster");
        require(dagger && dagger->mState.mRecord == "record:dagger", "Bound weapon was not equipped");
        graph.setAttribute(mage, "PlayerMagicDisabled", true, true);
        for (int i = 0; i < 40; ++i)
            scripts.step(0.05);
        require(!ally->mValid && !dagger->mValid && !graph.equipped("500", "CarriedRight"),
            "Temporary combat objects survived effect expiration");
    }

    void addCombatWeapon(
        EsmLoader::WorldContent& content, RecordCatalog& records, std::string name, int type, double damage,
        std::string model = {})
    {
        auto& catalog = content.mInventory;
        const auto key = "record:" + name;
        catalog.mRecords[key]
            = { .mKind = Kind::Weapon, .mRecord = key, .mStack = ItemStack{ .mLegacy = { .mCondition = 100, .mType = type } } };
        catalog.mCombatStats[key]
            = { { "Type", double(type) }, { "Condition", 100. }, { "Min", damage }, { "Max", damage } };
        catalog.mContents[catalog.mPlaced.front().mRecord].mEntries.push_back({ key, 1 });
        records.insert({ &MorrowindRecords::Weapon, name, {}, std::move(model),
            { { "Type", double(type) }, { "Flags", 0. } } });
    }

    void verifyRangedTargetSelection()
    {
        auto content = arena();
        auto& catalog = content->mInventory;
        auto& archer = catalog.mPlaced.front();
        archer.mAttributes = { { "Fight", 100. }, { "FortifyAttack", 200. } };
        archer.mRotation.mZ = -east;
        auto records = std::make_shared<RecordCatalog>();
        addCombatWeapon(*content, *records, "bow", 9, 10);
        addCombatWeapon(*content, *records, "arrow", 12, 5);
        addCombatWeapon(*content, *records, "weak", 12, 1);
        addCombatWeapon(*content, *records, "bolt", 13, 50);
        addCombatWeapon(*content, *records, "sword", 1, 3);
        auto bundle = std::make_shared<Bundle>();
        bundle->mRecords = records;
        WorldSession world({}, DoorState{ 502 }, {}, bundle, {}, content);
        world.startObjects();
        SessionScripts scripts(world, SessionMode::Multiplayer);
        auto& graph = *world.graph();
        const auto addPlayer = [&](const char* name, float x) {
            const auto id = world.createCharacter(AccountId::generate(), name)->mActor.mId;
            world.addPlayer(world.players().at(id));
            const auto actor = graph.find("actor:" + std::to_string(id));
            actor->mState.mPosition = { x, 0, 0 };
            return actor;
        };
        const auto far = addPlayer("First", -250);
        const auto nearPlayer = addPlayer("Second", 60);
        graph.mActiveCells.insert(far->mState.mParent);
        for (int i = 0; i < 6; ++i)
            scripts.step(0.05);
        const auto npc = graph.find("500");
        require(npc->mState.mAttributes.at("CombatTarget") == Value(nearPlayer->mState.mId),
            "AI selected the first player instead of the closer threat");
        const auto ammo = graph.equipped("500", "Ammunition");
        require(ammo && ammo->mState.mRecord == "record:arrow", "Archer selected weak or incompatible ammunition");
        for (int i = 0; i < 120; ++i)
            scripts.step(0.05);
        const auto blade = graph.equipped("500", "CarriedRight");
        require(blade && blade->mState.mRecord == "record:sword", "Archer did not switch after running out of arrows");
    }

    auto combatArenaWithFloor()
    {
        auto content = arena();
        auto floor = std::make_shared<Resource::CollisionShape>();
        floor->mRoot = Physics::Box{ { 512, 512, 4 } };
        content->mGeometry.push_back({ 601, floor, { 0, 0, -4 } });
        return content;
    }

    enum class RangedScenario
    {
        ChangeStance,
        Spear,
        Wall,
        Cliff
    };

    void verifyRangedMovement(int type, SessionMode mode, RangedScenario scenario = RangedScenario::ChangeStance)
    {
        auto content = combatArenaWithFloor();
        auto& catalog = content->mInventory;
        auto& archer = catalog.mPlaced.front();
        const float start = scenario == RangedScenario::Cliff ? 400.f : 96.f;
        archer.mPosition = { start, 0, 0 };
        archer.mRotation.mZ = -east;
        archer.mAttributes = { { "Fight", 100. }, { "FortifyAttack", 200. } };
        catalog.mRecords[archer.mRecord] = archer;
        content->mActorBounds = [](const auto&, const auto*) { return Physics::ActorBounds{ 16, 120, 24 }; };
        // The rear probe must use half-depth, not the smaller body radius.
        if (scenario == RangedScenario::Wall)
            content->mGeometry.push_back(box(602, { start + 42, 0, 60 }));

        auto records = std::make_shared<RecordCatalog>();
        const bool creature = type == 9 && mode == SessionMode::Multiplayer;
        if (creature)
        {
            archer.mKind = Kind::Creature;
            archer.mModel = "r/archer.nif";
            catalog.mRecords[archer.mRecord] = archer;
            catalog.mCombatStats[archer.mRecord] = { { "Combat", 100. }, { "Model", archer.mModel } };
            records->insert({ &MorrowindRecords::Creature, "target", {}, archer.mModel,
                { { "Flags", 4. }, { "Scale", 1. } } });
        }
        addCombatWeapon(*content, *records, "shooter", type, 5, "w/shooter.nif");
        if (type != 11)
            addCombatWeapon(*content, *records, "ammo", type + 3, 2);
        catalog.mContents[archer.mRecord].mEntries.back().mCount = 8;
        const bool spear = scenario == RangedScenario::Spear;
        if (spear)
        {
            catalog.mRecords["record:spear"] = {
                .mKind = Kind::Weapon, .mRecord = "record:spear",
                .mStack = ItemStack{ .mLegacy = { .mCondition = 100, .mType = 6 } }
            };
            catalog.mCombatStats["record:spear"] = { { "Type", 6. }, { "Reach", 1.5 }, { "Condition", 100. } };
        }
        catalog.mContents["record:player"].mEntries = { { spear ? "record:spear" : "record:shooter", 1 } };
        bool sampled = false;
        content->mLoadAnimationKeys = [&](std::string_view path) -> World::AnimationKeys {
            const std::map<std::string, float> shot
                = { { "shoot start", 0.f }, { "shoot min attack", 0.25f }, { "shoot max attack", 0.25f },
                      { "shoot min hit", 0.25f }, { "shoot release", 1.f }, { "shoot follow stop", 1.5f } };
            World::AnimationKeys keys{
                .mGroups = { { "bowandarrow", shot }, { "crossbow", shot }, { "throwweapon", shot } }
            };
            keys.mSampleAttachment = [&, path = std::string(path)](float time, std::string_view model,
                                         std::string_view bone, std::string_view part, std::string_view socket, float)
                -> std::optional<Point> {
                if (time != 1 || path != (creature ? "meshes/r/xarcher.kf" : "meshes/xbase_anim.kf")
                    || model != (creature ? "meshes/r/archer.nif" : "meshes/base_anim.nif"))
                    return {};
                if (type == 9 && (bone != "Weapon Bone Left" || part != "meshes/w/shooter.nif" || socket != "ArrowBone"))
                    return {};
                if ((type == 10 && bone != "ArrowBone") || (type == 11 && bone != "Weapon Bone"))
                    return {};
                sampled = true;
                return Point{ 0, 15, 78 };
            };
            return keys;
        };

        auto bundle = std::make_shared<Bundle>();
        bundle->mRecords = records;
        WorldSession world({}, DoorState{ 502 }, {}, bundle, {}, content);
        world.startObjects();
        auto& graph = *world.graph();
        graph.mGameSettings["fcombatdistance"] = 128.;
        graph.mGameSettings["fhandtohandreach"] = 1.5;
        graph.mGameSettings["fprojectilemaxspeed"] = 600.;
        SessionScripts scripts(world, mode);
        const auto id = world.createCharacter(AccountId::generate(), "Defender")->mActor.mId;
        world.addPlayer(world.players().at(id));
        const auto player = graph.find("actor:" + std::to_string(id));
        const auto actor = graph.find("500");
        const auto& attrs = actor->mState.mAttributes;
        const auto& position = actor->mState.mPosition;
        graph.mActiveCells.insert(actor->mState.mParent);
        player->mState.mPosition = { start - (spear ? 337.f : 96.f), 0, 0 };
        if (spear)
            graph.setAttribute(player, "Stance", std::string("Weapon"), true);
        if (scenario == RangedScenario::Cliff)
        {
            // A body below the ledge must not count as walkable support.
            graph.put({ .mId = "503",
                .mKind = Kind::Creature,
                .mParent = "cell:Arena",
                .mPosition = { start + 120, 0, -140 },
                .mNetworkId = 503,
                .mAttributes = { { "Scripted", true } } });
        }
        ObjectPtr weapon;
        for (const auto& [key, node] : graph.objects())
            if (node->mState.mKind == Kind::Weapon && node->mState.mParent == "inventory:" + player->mState.mId)
                weapon = node;
        require(weapon
                && world.inventory().execute(player->mState.mId,
                    { .mAction = InventoryAction::Equip,
                        .mTarget = weapon->mState.mId,
                        .mSlot = "CarriedRight",
                        .mRevision = weapon->mState.mRevision },
                    true),
            "Could not equip defender's weapon");
        const auto advance = [&](int ticks) {
            for (int i = 0; i < ticks; ++i)
                scripts.step(1. / 32);
        };
        for (int i = 0; i < 64 && !attrs.contains("AttackPhase"); ++i)
            advance(1);
        require(attrs.contains("AttackType") && attrs.at("AttackType") == Value(std::string("shoot")),
            "Archer did not start a ranged attack");
        const auto ammunition = graph.equipped("500", type == 11 ? "CarriedRight" : "Ammunition");
        require(ammunition && ammunition->mState.mStack->mCount == 8,
            "Drawing a ranged attack split the ammunition or thrown weapon stack");
        if (spear)
        {
            // 128 base * 1.5 spear reach * 1.5 retreat factor + both half-depths = 336.
            require(std::abs(position.mX - start) < 0.01f, "Archer retreated outside spear range");
            player->mState.mPosition.mX += 2;
            advance(4);
            require(std::abs(position.mX - start) < 0.01f, "Archer changed retreat between reaction ticks");
            advance(10);
            require(position.mX > start, "Archer ignored the drawn spear's reach");
            return;
        }
        if (scenario != RangedScenario::ChangeStance)
        {
            advance(12);
            require(std::abs(position.mX - start) < 0.01f && std::abs(position.mY) < 0.01f,
                "Archer backed into an obstacle or over a cliff");
            return;
        }

        // A sheathed bow is no defense. Drawing it changes the decision on the next reaction tick.
        const float draw = position.mX;
        graph.setAttribute(player, "Stance", std::string("Weapon"), true);
        advance(4);
        require(position.mX > draw && attrs.at("AttackPhase") == Value(std::string("Windup")),
            "Archer stopped backing up between reaction ticks during draw");
        // A reaction takes 0.15 to 0.35 seconds, plus the tick that observes expiry.
        advance(9);
        const float stopped = position.mX;
        advance(2);
        require(std::abs(position.mX - stopped) < 0.01f, "Archer backed away from an active ranged weapon");
        graph.setAttribute(player, "Stance", std::string("Spell"), true);
        advance(14);
        require(position.mX > stopped && attrs.at("AttackPhase") == Value(std::string("Strike"))
                && !player->mState.mAttributes.contains("CombatRevision"),
            "Archer did not resume retreat before projectile release");
        const float release = position.mX;
        advance(10);
        require(position.mX > release && std::abs(position.mY) < 0.01f && attrs.contains("AttackPhase"),
            "Ranged release or follow-through interrupted retreat");
        // Travel time now depends on the weapon settings and actual draw strength.
        for (int i = 0; i < 32 && !player->mState.mAttributes.contains("CombatRevision"); ++i)
            advance(1);
        require(number(player, "CombatRevision") == 1
                && player->mState.mAttributes.at("CombatEvent") == Value(std::string("Hit")),
            "Archer failed to hit after projectile travel");
        const auto events = [&](std::string_view name) {
            return std::ranges::count_if(graph.mReplication.mOutgoing, [&](const auto& event) {
                return event.mName == name && event.mPlayer == "player:" + std::to_string(id);
            });
        };
        require(events("Numidium.ProjectileLaunch") == 1 && events("Numidium.ProjectileImpact") == 1,
            "Expected one launch and impact per observer, without per-tick flight messages");
        require(sampled, "Archer did not sample its release-key attachment");
        for (const auto& event : graph.mReplication.mOutgoing)
            if (event.mName == "Numidium.ProjectileLaunch")
            {
                require(std::abs(std::get<double>(event.mArguments.at(5)) - position.mZ - 78) < 1,
                    "Observer did not receive the sampled attachment height");
            }
    }

    void verifyWeaponReplacement(SessionMode mode, float yaw, float pitch,
        const EsmLoader::WorldContent* installed = nullptr, bool blocked = false)
    {
        auto content = arena();
        if (installed)
            content->mLoadAnimationKeys = installed->mLoadAnimationKeys;
        if (blocked)
            content->mGeometry.push_back(box(602, { -45, 0, 90 }));
        auto records = std::make_shared<RecordCatalog>();
        addCombatWeapon(*content, *records, "chargen dagger", 0, 4);
        addCombatWeapon(*content, *records, "iron arrow", 12, 1);
        addCombatWeapon(*content, *records, "long bow", 9, 4, "w/w_longbow.nif");
        content->mInventory.mContents[content->mInventory.mPlaced.front().mRecord].mEntries.clear();
        content->mInventory.mContents["record:player"].mEntries
            = { { "record:chargen dagger", 1 }, { "record:iron arrow", 54 }, { "record:long bow", 3 } };
        auto bundle = std::make_shared<Bundle>();
        bundle->mRecords = records;
        WorldSession world({}, DoorState{ 502 }, {}, bundle, {}, content);
        world.startObjects();
        world.graph()->mGameSettings["fprojectilethrownstorechance"] = 100.;
        SessionScripts scripts(world, mode);
        const auto id = world.createCharacter(AccountId::generate(), "Archer")->mActor.mId;
        world.addPlayer(world.players().at(id));
        auto& graph = *world.graph();
        const auto actor = "actor:" + std::to_string(id);
        const auto gear = graph.find("equipment:" + actor);
        const auto dagger = graph.find("stack:1");
        const auto arrows = graph.find("stack:2");
        const auto bow = graph.find("stack:3");
        const auto use = [&](const ObjectPtr& item, std::string slot) {
            return item
                && world.inventory().execute(actor,
                    { InventoryAction::Use, item->mState.mId, {}, slot, item->mState.mStack->mCount,
                        item->mState.mRevision },
                    false);
        };
        require(use(dagger, "CarriedRight") && use(arrows, "Ammunition"), "Initial archer equipment failed");
        const auto revision = gear->mState.mRevision;
        const auto original = bow->mState;
        const auto objects = graph.objects().size();
        const auto events = graph.mOutgoingTransactions.size();
        const auto approve = graph.mEquipmentRequested;
        int requests = 0;
        graph.mEquipmentRequested = [&](const World::EquipmentChange& change) {
            ++requests;
            return change.mAction == InventoryAction::Equip ? World::EquipmentDecision::Deny
                                                            : World::EquipmentDecision::Allow;
        };
        require(!use(bow, "CarriedRight") && requests == 2 && gear->mState.mRevision == revision
                && graph.objects().size() == objects && graph.mOutgoingTransactions.size() == events
                && bow->mState.mRevision == original.mRevision && bow->mState.mStack->mCount == 3
                && graph.equipped(actor, "CarriedRight") == dagger && bow->mState.mStack->mSlot.empty(),
            "Rejected weapon replacement changed the loadout");
        graph.mEquipmentRequested = approve;
        require(use(bow, "CarriedRight") && gear->mState.mRevision == revision + 1
                && graph.equipped(actor, "CarriedRight") == bow && graph.equipped(actor, "Ammunition") == arrows
                && dagger->mState.mStack->mSlot.empty() && dagger->mState.mParent == "inventory:" + actor
                && arrows->mState.mStack->mCount == 54 && graph.mConsumables.empty()
                && bow->mState.mStack->mCount == 1 && graph.mOutgoingTransactions.size() == events + 1
                && graph.mOutgoingTransactions.back().mAction == InventoryAction::Equip
                && graph.mOutgoingTransactions.back().mItems.at(0).mCount == 1,
            "Using a bow did not replace the dagger in a single equip transaction");
        const auto remainder = std::ranges::find_if(graph.objects(), [&](const auto& pair) {
            const auto& state = pair.second->mState;
            return pair.second != bow && state.mParent == original.mParent && state.mRecord == original.mRecord;
        });
        require(graph.objects().size() == objects + 1 && remainder != graph.objects().end()
                && remainder->second->mState.mStack->mSlot.empty() && remainder->second->mState.mStack->mCount == 2,
            "Equipping a bow lost or duplicated the rest of the stack");
        const auto spare = remainder->second;
        auto fighter = graph.find(actor);
        graph.mActiveCells.insert(fighter->mState.mParent);
        graph.setAttribute(fighter, "FortifyAttack", 200., true);
        graph.mCombatInputs.emplace_back(fighter, CombatRequest{ 1, CombatAction::BeginAttack, "best" });
        scripts.step(0.05);
        require(fighter->mState.mAttributes.at("AttackType") == Value(std::string("shoot"))
                && arrows->mState.mStack->mCount == 54,
            "Swapped bow failed to draw with the equipped arrows");
        for (int i = 0; i < 30; ++i)
            scripts.step(0.05);
        fighter->mState.mRotation = { pitch, 0, yaw };
        const auto report = [&](double sequence, double z) {
            graph.deliver({ "Numidium.ReleaseAttachment", { sequence, 0., 0., z, true, !installed },
                "player:" + std::to_string(id) });
        };
        report(pitch < 0 ? 1 : 2, pitch > 0 ? 200 : 84);
        graph.mCombatInputs.emplace_back(fighter, CombatRequest{ 2, CombatAction::ReleaseAttack, {} });
        for (int i = 0; i < 20 && arrows->mState.mStack->mCount == 54; ++i)
            scripts.step(0.05);
        if (blocked)
        {
            // The installed longbow extends through the wall at its release key.
            require(arrows->mState.mStack->mCount == 53 && !fighter->mMechanics.contains("Pending1")
                    && std::ranges::any_of(graph.mReplication.mOutgoing, [](const auto& event) {
                           return event.mName == "Numidium.ProjectileImpact"
                               && std::get<std::string>(event.mArguments.at(2)) == "Hit"
                               && std::abs(std::get<double>(event.mArguments.at(3)) + 39) < 1;
                       }),
                "Obstructed bow did not immediately impact the near face of the wall");
            return;
        }
        require(fighter->mMechanics.contains("Pending1") && arrows->mState.mStack->mCount == 53,
            "Bow release must consume one arrow and launch one missile");
        const auto& flight = fighter->mMechanics.at("Pending1");
        // Camera forward is local pitch followed by world yaw. East/west shots must still have pitch.
        const Point aim{ std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), -std::sin(pitch) };
        require(flight.at("Visual") == Value(std::string("iron arrow"))
                && std::abs(std::get<double>(flight.at("VX")) - 3000 * aim.mX) < 0.01
                && std::abs(std::get<double>(flight.at("VY")) - 3000 * aim.mY) < 0.01
                && std::abs(std::get<double>(flight.at("VZ")) - 3000 * aim.mZ) < 0.01,
            "Full draw did not launch the equipped arrow along the camera's crosshair direction");
        const double height = std::get<double>(flight.at("Z"));
        if (installed)
            require(std::abs(std::get<double>(flight.at("X")) - fighter->mState.mPosition.mX) > 64
                    && height - fighter->mState.mPosition.mZ > 100,
                "Installed first-person bow used the hull or an earlier draw pose");
        else if (pitch == 0)
            require(std::abs(height - fighter->mState.mPosition.mZ - 84) < 0.01,
                "Valid nocked attachment was ignored or pushed away from the bow");
        else
            require(height < 150 && std::abs(height - fighter->mState.mPosition.mZ - 84) > 0.01,
                "Stale or implausible release attachment changed the launch point");
        if (mode == SessionMode::Multiplayer)
        {
            // A player arriving mid-flight gets the current trajectory once.
            const auto observer = world.createCharacter(AccountId::generate(), "Observer")->mActor.mId;
            world.addPlayer(world.players().at(observer));
            graph.find("actor:" + std::to_string(observer))->mState.mPosition = { 0, 150, 0 };
        }
        scripts.step(0.05);
        const auto& moved = fighter->mMechanics.at("Pending1");
        require(std::get<double>(moved.at("VZ")) < 3000 * aim.mZ
                && std::get<double>(moved.at("Z")) < height + 150 * aim.mZ,
            "Gravity did not pull the arrow below the aim line");
        const auto target = graph.find("500");
        target->mState.mPosition = { 260 * aim.mX, 260 * aim.mY, 30 + 260 * aim.mZ };
        require(bow->mState.mStack->mLegacy.mCondition == 100, "Launcher wore out before impact");
        scripts.step(0.05);
        require(!fighter->mMechanics.contains("Pending1") && number(target, "Health") < 100
                && bow->mState.mStack->mLegacy.mCondition == 99 && spare->mState.mStack->mLegacy.mCondition == 100,
            "A target moving into the flight path should intercept the arrow and wear the launcher once");
        require(std::ranges::any_of(graph.objects(), [](const auto& pair) {
            const auto& state = pair.second->mState;
            return state.mParent == "inventory:500" && state.mRecord == "record:iron arrow"
                && state.mStack && state.mStack->mCount == 1;
        }), "Recoverable arrow was not added to the victim's inventory");
        const auto observers = mode == SessionMode::Multiplayer ? 2 : 1;
        for (const auto name : { "Numidium.ProjectileLaunch", "Numidium.ProjectileImpact" })
            require(std::ranges::count_if(graph.mReplication.mOutgoing,
                        [&](const auto& event) { return event.mName == name; }) == observers,
                "Late observer did not receive a consistent projectile lifecycle");
    }

    void verifyArcherLoot(SessionMode mode)
    {
        auto content = combatArenaWithFloor();
        auto& catalog = content->mInventory;
        auto& archer = catalog.mPlaced.front();
        archer.mKind = Kind::Creature;
        archer.mPosition = { 80, 0, 0 };
        archer.mRotation.mZ = -east;
        archer.mAttributes = { { "Fight", 100. } };
        catalog.mRecords[archer.mRecord] = archer;
        catalog.mCombatStats[archer.mRecord] = { { "Combat", 50. }, { "Sneak", 50. } };
        auto records = std::make_shared<RecordCatalog>();
        records->insert({ &MorrowindRecords::Creature, "target", {}, {}, { { "Flags", 4. } } });
        addCombatWeapon(*content, *records, "long bow", 9, 4);
        addCombatWeapon(*content, *records, "iron arrow", 12, 1);
        catalog.mContents[archer.mRecord].mEntries.back().mCount = 54;
        auto bundle = std::make_shared<Bundle>();
        bundle->mRecords = records;
        WorldSession world({}, DoorState{ 502 }, {}, bundle, {}, content);
        world.startObjects();
        SessionScripts scripts(world, mode);
        const auto id = world.createCharacter(AccountId::generate(), "Looter")->mActor.mId;
        world.addPlayer(world.players().at(id));
        auto& graph = *world.graph();
        const auto actor = "actor:" + std::to_string(id);
        const auto bag = graph.find("inventory:" + actor);
        const auto corpse = graph.find("500");
        const auto contents = graph.find("inventory:500");
        const auto gear = graph.find("equipment:500");
        graph.mActiveCells.insert(corpse->mState.mParent);
        for (int i = 0; i < 10 && !graph.equipped("500", "CarriedRight"); ++i)
            scripts.step(0.05);
        const auto bow = graph.equipped("500", "CarriedRight");
        const auto arrows = graph.equipped("500", "Ammunition");
        require(bow && arrows && arrows->mState.mStack->mCount == 54, "Skeleton archer failed to equip its gear");
        const auto run = [&](InventoryRequest request) { return world.inventory().execute(actor, request, false); };
        const auto take = [&](const ObjectPtr& item, unsigned count) {
            return InventoryRequest{ InventoryAction::Transfer, item->mState.mId, bag->mState.mId, {}, count,
                item->mState.mRevision, bag->mState.mRevision };
        };
        const InventoryRequest open{
            .mAction = InventoryAction::Open, .mTarget = "500", .mRevision = corpse->mState.mRevision
        };
        require(!run(open), "Living archer allowed looting");
        graph.setAttribute(corpse, "Dead", true, true);
        require(run(open), "Could not open the skeleton archer's inventory");
        const auto one = take(arrows, 1);
        require(run(one) && !run(one) && arrows->mState.mStack->mCount == 53
                && graph.equipped("500", "Ammunition") == arrows,
            "Partial loot detached the remaining ammunition or accepted a stale request");
        const auto revision = gear->mState.mRevision;
        if (mode == SessionMode::Private)
        {
            require(run(take(bow, 1)) && !graph.equipped("500", "CarriedRight")
                    && graph.equipped("500", "Ammunition") == arrows,
                "Looting the bow disturbed the ammunition");
            require(run(take(arrows, 53)), "Could not take the last equipped arrows");
        }
        else
        {
            const InventoryRequest all{ .mAction = InventoryAction::TakeAll,
                .mTarget = contents->mState.mId,
                .mRevision = contents->mState.mRevision };
            const auto approve = graph.mEquipmentRequested;
            int requests = 0;
            graph.mEquipmentRequested = [&](const World::EquipmentChange& change) {
                require(
                    change.mActor == corpse && change.mAction == InventoryAction::Unequip, "Wrong loot event owner");
                return ++requests == 2 ? World::EquipmentDecision::Deny : World::EquipmentDecision::Allow;
            };
            require(!run(all) && requests == 2 && gear->mState.mRevision == revision && gear->mState.mSlots.size() == 2,
                "Take All partially committed a rejected unequip");
            graph.mEquipmentRequested = approve;
            require(run(all) && gear->mState.mRevision == revision + 1, "Take All failed to clear both slots together");
        }
        require(
            gear->mState.mSlots.empty() && bow->mState.mParent == bag->mState.mId && bow->mState.mStack->mSlot.empty(),
            "Loot retained an equipment slot");
        unsigned total = 0;
        for (const auto& [key, node] : graph.objects())
            if (node->mState.mRecord == "record:iron arrow" && node->mState.mParent == bag->mState.mId)
            {
                require(node->mState.mStack->mSlot.empty(), "Looted arrows arrived equipped");
                total += node->mState.mStack->mCount;
            }
        require(total == 54, "Loot lost or duplicated arrows");
    }

    void verifyCreatureWeaponSkill(double stealth)
    {
        auto content = combatArenaWithFloor();
        auto& catalog = content->mInventory;
        auto& creature = catalog.mPlaced.front();
        creature.mKind = Kind::Creature;
        creature.mAttributes = { { "Fight", 100. } };
        catalog.mRecords[creature.mRecord] = creature;
        catalog.mCombatStats[creature.mRecord] = { { "Combat", 100. }, { "Sneak", stealth } };
        auto records = std::make_shared<RecordCatalog>();
        records->insert({ &MorrowindRecords::Creature, "target", {}, {}, { { "Flags", 4. } } });
        records->insert({ &MorrowindRecords::Skill, "ShortBlade", {}, {}, { { "Specialization", 2. } } });
        addCombatWeapon(*content, *records, "dagger", 0, 20);
        addCombatWeapon(*content, *records, "sword", 1, 10);
        for (auto& entry : catalog.mContents[creature.mRecord].mEntries)
            entry.mCount = 2;
        auto bundle = std::make_shared<Bundle>();
        bundle->mRecords = records;
        WorldSession world({}, DoorState{ 502 }, {}, bundle, {}, content);
        world.startObjects();
        SessionScripts scripts(world);
        const auto id = world.createCharacter(AccountId::generate(), "Defender")->mActor.mId;
        world.addPlayer(world.players().at(id));
        auto& graph = *world.graph();
        graph.mActiveCells.insert(graph.find("500")->mState.mParent);
        for (int i = 0; i < 10; ++i)
            scripts.step(0.05);
        const auto weapon = graph.equipped("500", "CarriedRight");
        require(weapon && weapon->mState.mStack->mCount == 1
                && weapon->mState.mRecord == (stealth == 0 ? "record:sword" : "record:dagger"),
            "Creature must use Stealth for dagger eligibility and Combat for accuracy");
    }

    void verifyWeaponSwitching(SessionMode mode)
    {
        auto content = combatArenaWithFloor();
        auto& catalog = content->mInventory;
        auto& archer = catalog.mPlaced.front();
        archer.mRotation.mZ = -east;
        archer.mAttributes = { { "Fight", 100. }, { "FortifyAttack", 200. } };
        catalog.mRecords[archer.mRecord] = archer;
        auto records = std::make_shared<RecordCatalog>();
        // The bow wins only with the range bonus. Keep spare arrows throughout the test.
        addCombatWeapon(*content, *records, "bow", 9, 4);
        catalog.mRecords["record:bow"].mStack->mLegacy.mScript = "scripted";
        addCombatWeapon(*content, *records, "arrow", 12, 1);
        catalog.mContents[archer.mRecord].mEntries.back().mCount = 10;
        addCombatWeapon(*content, *records, "sword", 1, 12);
        catalog.mCombatStats["record:sword"]["Reach"] = 1.8;
        catalog.mContents["record:player"].mEntries.push_back({ "record:sword", 1 });
        records->insert({ &MorrowindRecords::MagicEffect, "FireDamage", {}, {}, { { "Speed", 0.2 } } });
        catalog.mMagic["spell:unknown"] = catalog.mMagic.at("spell:bolt");
        catalog.mMagic["enchantment:burst"] = { 2, 6, { { "FireDamage", {}, 2, 0, 1, 2, 2 } } };
        content->mLoadAnimationKeys = [](std::string_view) -> World::AnimationKeys {
            return { .mGroups
                = { { "bowandarrow",
                        { { "equip start", 0.f }, { "equip stop", 0.5f }, { "shoot start", 1.f },
                            { "shoot min attack", 1.25f }, { "shoot max attack", 1.25f }, { "shoot min hit", 1.25f },
                            { "shoot release", 1.5f }, { "shoot follow stop", 2.f } } },
                    { "weapononehand", { { "equip start", 0.f }, { "equip stop", 5.f } } } } };
        };

        auto bundle = std::make_shared<Bundle>();
        bundle->mRecords = records;
        WorldSession world({}, DoorState{ 502 }, {}, bundle, {}, content);
        world.startObjects();
        auto& graph = *world.graph();
        graph.mGameSettings["fcombatdistance"] = 128.;
        graph.mGameSettings["fcombatdelaynpc"] = 10.;
        graph.mGameSettings["ftargetspellmaxspeed"] = 1000.;
        SessionScripts scripts(world, mode);
        const auto id = world.createCharacter(AccountId::generate(), "Defender")->mActor.mId;
        world.addPlayer(world.players().at(id));
        const auto player = graph.find("actor:" + std::to_string(id));
        const auto actor = graph.find("500");
        graph.mActiveCells.insert(actor->mState.mParent);
        const auto advance = [&](int ticks, float distance) {
            for (int i = 0; i < ticks; ++i)
            {
                player->mState.mPosition = actor->mState.mPosition;
                player->mState.mPosition.mX -= distance;
                scripts.step(1. / 32);
            }
        };
        const auto wielding = [&](std::string_view name) {
            const auto weapon = graph.equipped("500", "CarriedRight");
            return weapon && weapon->mState.mRecord == name;
        };
        const auto& attrs = actor->mState.mAttributes;
        advance(15, 300);
        require(wielding("record:bow") && !attrs.contains("AttackPhase"), "Archer attacked before drawing the bow");
        for (int i = 0; i < 20 && !attrs.contains("AttackPhase"); ++i)
            advance(1, 300);
        require(attrs.contains("AttackPhase"), "Archer failed to shoot after drawing");
        advance(27, 96);
        require(wielding("record:bow") && attrs.contains("AttackPhase"), "Archer switched during follow-through");
        advance(20, 96);
        require(wielding("record:sword"), "Archer did not switch to melee at close range");
        advance(14, 200);
        require(wielding("record:bow"), "Direct weapon swap incorrectly waited for another draw animation");

        ObjectPtr sword;
        ObjectPtr ring;
        for (const auto& [key, node] : graph.objects())
            if (node->mState.mParent == "inventory:" + player->mState.mId)
            {
                if (node->mState.mRecord == "record:sword")
                    sword = node;
                if (node->mState.mRecord == "record:ring")
                    ring = node;
            }
        require(sword && ring
                && world.inventory().execute(player->mState.mId,
                    { .mAction = InventoryAction::Equip,
                        .mTarget = sword->mState.mId,
                        .mSlot = "CarriedRight",
                        .mRevision = sword->mState.mRevision },
                    true),
            "Missing defender equipment");
        advance(14, 200);
        require(wielding("record:sword"), "Archer ignored the threat of a sheathed long weapon");
        graph.setAttribute(player, "Stance", std::string("Spell"), true);
        const auto select = [&](const std::string& source, bool item) {
            graph.deliver({ "Numidium.MagicSelection", { source, item }, "player:" + std::to_string(id) });
            advance(14, 300);
        };
        select("bolt", false);
        require(wielding("record:bow"), "Archer ignored the selected spell's projectile speed");
        select("unknown", false);
        require(wielding("record:sword"), "An unlearned spell changed the player's threat range");
        select(ring->mState.mId, true);
        require(wielding("record:bow"), "Archer ignored the selected enchanted item");
        select("", false);
        require(wielding("record:sword"), "Clearing magic selection left stale attack range");
    }

    void verifyMeleeMovement(Kind kind, SessionMode mode)
    {
        auto content = combatArenaWithFloor();
        auto& catalog = content->mInventory;
        auto& fighter = catalog.mPlaced.front();
        fighter.mKind = kind;
        fighter.mPosition = { 148, 0, 0 };
        fighter.mRotation.mZ = -east;
        fighter.mAttributes = { { "Fight", 100. }, { "FortifyAttack", 200. } };
        if (kind == Kind::Creature)
        {
            fighter.mModel = "r/rat.nif";
            catalog.mCombatStats[fighter.mRecord]
                = { { "Bipedal", false }, { "Combat", 100. }, { "Attack1Min", 5. }, { "Attack1Max", 5. } };
        }
        else
        {
            catalog.mRecords["record:blade"] = {
                .mKind = Kind::Weapon, .mRecord = "record:blade",
                .mStack = ItemStack{ .mLegacy = { .mCondition = 100, .mType = 1 } }
            };
            catalog.mCombatStats["record:blade"] = { { "Type", 1. }, { "Min", 5. }, { "Max", 5. }, { "Reach", 1. },
                { "Condition", 100. }, { "Speed", 1. } };
            catalog.mContents[fighter.mRecord].mEntries = { { "record:blade", 1 } };
        }
        catalog.mRecords[fighter.mRecord] = fighter;
        content->mLoadAnimationKeys = [](std::string_view) -> World::AnimationKeys {
            return { .mGroups = {
                         { "attack1", { { "start", 0.f }, { "hit", 0.75f }, { "stop", 1.25f } } },
                         { "weapononehand",
                             { { "chop start", 0.f }, { "chop min attack", 0.25f }, { "chop max attack", 0.25f },
                                 { "chop min hit", 0.25f }, { "chop hit", 0.75f }, { "chop small follow start", 1.f },
                                 { "chop small follow stop", 1.5f }, { "chop medium follow start", 1.f },
                                 { "chop medium follow stop", 1.5f }, { "chop large follow start", 1.f },
                                 { "chop large follow stop", 1.5f } } },
                     } };
        };

        WorldSession world({}, DoorState{ 502 }, {}, std::make_shared<Bundle>(), {}, content);
        world.startObjects();
        world.graph()->mGameSettings["fcombatdelaynpc"] = 1.;
        world.graph()->mGameSettings["fcombatdelaycreature"] = 1.;
        SessionScripts scripts(world, mode);
        const auto id = world.createCharacter(AccountId::generate(), "Target")->mActor.mId;
        world.addPlayer(world.players().at(id));
        auto& graph = *world.graph();
        const auto player = graph.find("actor:" + std::to_string(id));
        const auto actor = graph.find("500");
        const auto& attrs = actor->mState.mAttributes;
        graph.mActiveCells.insert(actor->mState.mParent);
        // Build the tiles synchronously so worker timing cannot affect these fixed ticks.
        const auto nav = graph.mNavigation(actor->mState.mParent, actor->mState.mBounds);
        require(nav && !nav->findRoute({ 148, 0, 1 }, { -320, 0, 1 }).empty(), "Missing melee pursuit route");
        const auto advance = [&](int ticks) {
            for (int i = 0; i < ticks; ++i)
                scripts.step(1. / 32);
        };

        for (int i = 0; i < 64 && !attrs.contains("AttackPhase"); ++i)
            advance(1);
        require(attrs.contains("AttackPhase") && actor->mState.mPosition.mX > 96,
            "Melee attacker waited to finish approaching before swinging");
        const float start = actor->mState.mPosition.mX;
        advance(5);
        require(actor->mState.mPosition.mX < start
                && attrs.at("AttackPhase") == Value(std::string(kind == Kind::NPC ? "Windup" : "Strike")),
            "Starting a melee attack stopped the approach");

        // Pull out of reach mid-swing, then return just before the hit key.
        player->mState.mPosition.mX = -200;
        const float retreat = actor->mState.mPosition.mX;
        advance(17);
        require(actor->mState.mPosition.mX < retreat, "Melee attacker stopped pursuing during the strike");
        require(attrs.at("AttackPhase") == Value(std::string("Strike"))
                && !player->mState.mAttributes.contains("CombatEvent"),
            "Melee hit before the strike key");
        player->mState.mPosition = actor->mState.mPosition;
        player->mState.mPosition.mX -= 80;
        advance(2);
        require(number(player, "CombatRevision") == 1
                && player->mState.mAttributes.at("CombatEvent") == Value(std::string("Hit")),
            "Moving melee attacker failed to hit once at the strike key");

        player->mState.mPosition.mX = -320;
        const float hit = actor->mState.mPosition.mX;
        advance(2);
        require(
            actor->mState.mPosition.mX < hit && attrs.contains("AttackPhase"), "Melee follow-through blocked pursuit");

        // Keep the attacker flanked for a full randomized reaction interval.
        player->mState.mPosition = actor->mState.mPosition;
        player->mState.mPosition.mY += 70;
        const float side = actor->mState.mPosition.mY;
        bool dodged = false;
        for (int i = 0; i < 13; ++i)
        {
            actor->mState.mRotation.mZ = -east;
            advance(1);
            dodged |= std::abs(actor->mState.mPosition.mY - side) > 1;
        }
        require(dodged == (kind == Kind::NPC),
            "Unexpected dodge behavior during melee follow-through");
        advance(1);
        require(!attrs.contains("AttackPhase") && number(player, "CombatRevision") == 1,
            "Movement restarted the swing or produced an extra hit");
        advance(16);
        require(!attrs.contains("AttackPhase"), "Pursuit bypassed the melee attack cooldown");
    }

    void verifyCorpseLoot()
    {
        auto content = arena();
        auto& catalog = content->mInventory;
        auto& corpse = catalog.mPlaced.front();
        corpse.mAttributes = { { "Dead", true }, { "Health", 1. } };
        catalog.mCombatStats[corpse.mRecord]["MaxHealth"] = 0.;
        catalog.mRecords["record:coin"] = { .mKind = Kind::Miscellaneous, .mRecord = "record:coin", .mStack = ItemStack{} };
        catalog.mRecords["record:token"] = { .mKind = Kind::Miscellaneous, .mRecord = "record:token",
            .mStack = ItemStack{ .mLegacy = { .mScript = "quest" } } };
        catalog.mContents["record:random coins"]
            = { .mEntries = { { "record:coin", 1 } }, .mLeveled = true, .mEach = true };
        catalog.mContents[corpse.mRecord].mEntries
            = { { "record:random coins", 30 }, { "record:token", 1 }, { "record:coin", 2 }, { "record:token", 1 } };
        WorldSession world({}, DoorState{ 502 }, {}, std::make_shared<Bundle>(), {}, content);
        world.startObjects();
        SessionScripts scripts(world);
        const auto* player = world.createCharacter(AccountId::generate(), "Looter");
        world.addPlayer(*player);
        auto& graph = *world.graph();
        const auto actor = graph.find("500");
        graph.mActiveCells.insert(actor->mState.mParent);
        scripts.step(0.05);
        require(number(actor, "Health") == 0 && actor->mState.mAttributes.at("Dead") == Value(true),
            "Initializing a corpse restored health");
        const auto bag = graph.find("inventory:500");
        world.inventory().resolve(bag, 1);
        world.inventory().resolve(bag, 1);
        int coins = 0;
        int tokens = 0;
        for (const auto& [id, item] : graph.objects())
        {
            const auto& state = item->mState;
            if (state.mParent != bag->mState.mId)
                continue;
            if (state.mRecord == "record:coin")
            {
                ++coins;
                require(state.mStack->mCount == 32, "Lost or split independently rolled coins");
            }
            if (state.mRecord == "record:token")
                ++tokens;
        }
        require(coins == 1 && tokens == 2, "Corpse loot did not preserve scripted item identities");
    }

    void verifyPlayerCast(SessionMode mode)
    {
        auto content = arena();
        content->mInventory.mMagic.at("spell:open") = { 5, 5, { { "Chameleon", {}, 0, 0, 1, 25, 25 } } };
        content->mLoadAnimationKeys = [](std::string_view) -> World::AnimationKeys {
            return { .mGroups = { { "spellcast", { { "target start", 1.f }, { "target release", 1.5f },
                { "target stop", 2.f }, { "touch start", 2.f }, { "touch release", 2.25f }, { "touch stop", 3.f },
                { "self start", 3.f }, { "self release", 3.75f }, { "self stop", 4.f } } } } };
        };
        WorldSession world({}, DoorState{ 502 }, {}, std::make_shared<Bundle>(), {}, content);
        world.startObjects();
        SessionScripts scripts(world, mode);
        const auto id = world.createCharacter(AccountId::generate(), "Mage")->mActor.mId;
        world.addPlayer(world.players().at(id));
        auto& graph = *world.graph();
        const auto actor = graph.find("actor:" + std::to_string(id));
        const auto& attributes = actor->mState.mAttributes;
        graph.mActiveCells.insert(actor->mState.mParent);
        const auto advance = [&](int count) {
            for (int i = 0; i < count; ++i)
                scripts.step(0.0625);
        };
        const auto request = [&](CombatRequest command) {
            graph.mCombatInputs.emplace_back(actor, std::move(command));
            advance(1);
        };

        request({ 1, CombatAction::Cast, "bolt" });
        require(attributes.at("CastRange") == Value(std::string("target")) && number(actor, "Magicka") == 85,
            "Player bolt did not start its target clip and pay at wind-up");
        request({ 2, CombatAction::Cast, "veil" });
        advance(6);
        require(attributes.at("CastSpell") == Value(std::string("bolt")) && !actor->mMechanics.contains("Pending1"),
            "A second request replaced the active cast or released it early");
        actor->mState.mPosition = { 13, 21, 5 };
        actor->mState.mRotation.mZ = -east;
        actor->mState.mRotation.mX = -0.25f;
        advance(1);
        const auto& bolt = actor->mMechanics.at("Pending1");
        require(bolt.at("X") == Value(13.) && bolt.at("Y") == Value(21.) && bolt.at("Z") == Value(95.)
                && std::get<double>(bolt.at("VX")) < 0 && std::get<double>(bolt.at("VZ")) > 0,
            "Bolt did not use torso height, position and aim at release");
        advance(9);
        require(!attributes.contains("CastSpell") && number(actor, "Magicka") == 85
                && !actor->mMechanics.contains("Pending2"),
            "Cast recovered with stale presentation, double payment or duplicate bolt");

        request({ 3, CombatAction::Cast, "touch" });
        advance(3);
        const auto target = graph.find("500");
        target->mState.mPosition = { 73, 21, -65 };
        actor->mState.mRotation = { 1.f, 0, east };
        advance(1);
        require(number(target, "Health") == 98, "Touch missed a target below the player when facing east at release");
        target->mState.mPosition.mZ = 5;
        actor->mState.mRotation.mX = 0;
        advance(13);
        request({ 4, CombatAction::Cast, "veil" });
        advance(10);
        graph.setAttribute(actor, "PlayerMagicDisabled", true, true);
        advance(7);
        require(!attributes.contains("CastSpell") && !attributes.contains("CastRange")
                && (!attributes.contains("Chameleon") || number(actor, "Chameleon") == 0) && number(actor, "Magicka") == 75,
            "Interrupted spell released or refunded its cost");
        graph.setAttribute(actor, "PlayerMagicDisabled", false, true);
        request({ 5, CombatAction::Enchantment, "stack:2" });
        require(number(target, "Health") == 95 && !attributes.contains("Animation"),
            "An enchanted item waited for or started a spell animation");
        advance(17);
        request({ 6, CombatAction::Cast, "touch" });
        target->mState.mPosition.mX += 300;
        advance(5);
        require(number(actor, "Magicka") == 70 && number(target, "Health") == 95,
            "Missed touch should spend magicka without damaging a distant target");
        advance(12);
        graph.setAttribute(actor, "Magicka", 0., true);
        request({ 7, CombatAction::Cast, "veil" });
        require(attributes.at("CastFizzle") == Value(true), "Insufficient magicka skipped the cast animation");
        advance(17);
        require(!attributes.contains("CastFizzle") && (!attributes.contains("Chameleon") || number(actor, "Chameleon") == 0),
            "Insufficient magicka left a stale cast or applied its effect");
        graph.setAttribute(actor, "Magicka", 10., true);
        request({ 8, CombatAction::Cast, "veil" });
        graph.setAttribute(actor, "Silence", 1., true);
        advance(12);
        require(countSounds(graph, "Spell Failure Mysticism") == 1 && number(actor, "Magicka") == 5,
            "Silence acquired during casting did not cause one school-specific failure at release");
        advance(5);
        request({ 9, CombatAction::Cast, "open" });
        advance(11);
        require(!actor->mMechanics.contains("PowerUses"), "Power was spent before its self release key");
        advance(1);
        require(number(actor, "Chameleon") == 25 && number(actor, "Magicka") == 0
                && actor->mMechanics.at("PowerUses").contains("open"),
            "Power did not resolve once with the last available magicka");
        advance(5);
        graph.setAttribute(actor, "Magicka", 10., true);
        request({ 10, CombatAction::Cast, "open" });
        require(!attributes.contains("CastSpell") && number(actor, "Magicka") == 10,
            "Already spent power started a second cast");
    }

    void verifyActorCast(Kind kind, bool fallback = false)
    {
        auto content = combatArenaWithFloor();
        auto& catalog = content->mInventory;
        auto& caster = catalog.mPlaced.front();
        caster.mKind = kind;
        caster.mMorrowind.emplace();
        caster.mPosition = { 70, 0, 0 };
        caster.mRotation.mZ = -east;
        caster.mModel = "r/caster.nif";
        caster.mAttributes = { { "Fight", 100. } };
        catalog.mActors[caster.mRecord].mSpells = { "touch" };
        auto& effects = catalog.mMagic.at("spell:touch").mEffects;
        effects.push_back({ "Shield", {}, 1, 0, 1, 1, 1 });
        effects.push_back({ "Shield", {}, 1, 0, 2, 1, 1 });
        effects.push_back({ "FireDamage", {}, 1, 0, 0, 5, 5 });
        if (kind == Kind::NPC)
            catalog.mActors[caster.mRecord].mSkills["Destruction"] = 100;
        catalog.mRecords[caster.mRecord] = caster;
        auto records = std::make_shared<RecordCatalog>();
        const auto& type = kind == Kind::NPC ? MorrowindRecords::NPC : MorrowindRecords::Creature;
        records->insert({ &type, "target", {}, {}, { { "Magic", 100. } },
            { { "Spells", { std::string("touch") } } } });
        records->insert({ &MorrowindRecords::MagicEffect, "DamageHealth", {}, {},
            { { "Flags", 16. }, { "SchoolId", std::string("Destruction") }, { "BaseCost", 5. } } });
        records->insert({ &MorrowindRecords::MagicEffect, "Shield", {}, {}, { { "Flags", 32. } } });
        records->insert({ &MorrowindRecords::Spell, "touch", "Touch", {},
            { { "Type", 0. }, { "Cost", 5. }, { "Flags", 0. } }, {},
            { { "Effects", { { { "EffectId", std::string("DamageHealth") }, { "Range", 1. } } } } } });
        auto bundle = std::make_shared<Bundle>();
        bundle->mRecords = records;
        content->mLoadAnimationKeys = [fallback](std::string_view) -> World::AnimationKeys {
            if (fallback)
                return { .mGroups = { { "attack2", { { "start", 1.f }, { "hit", 1.25f }, { "stop", 2.f } } } } };
            return { .mGroups = { { "spellcast", { { "touch start", 1.f }, { "touch release", 1.5f },
                { "touch stop", 2.f } } } } };
        };
        WorldSession world({}, DoorState{ 502 }, {}, bundle, {}, content);
        world.startObjects();
        SessionScripts scripts(world);
        const auto* player = world.createCharacter(AccountId::generate(), "Target");
        world.addPlayer(*player);
        auto& graph = *world.graph();
        const auto actor = graph.find("actor:" + std::to_string(player->mActor.mId));
        const auto creature = graph.find("500");
        graph.setAttribute(actor, "ResistFire", 100., true);
        graph.mActiveCells.insert(actor->mState.mParent);
        for (int i = 0; i < 60 && !creature->mState.mAttributes.contains("CastRange"); ++i)
            scripts.step(0.05);
        require(creature->mState.mAttributes.contains("CastRange")
                && std::get<std::string>(creature->mState.mAttributes.at("CastSpell")) == "touch",
            "AI caster did not publish its spell for presentation");
        require(number(creature, "Magicka") == 95, "AI did not pay at cast start");
        if (fallback)
        {
            require(creature->mState.mAttributes.at("Animation") == Value(std::string("attack2"))
                    && number(actor, "Health") == 98,
                "Non-biped did not cast immediately while playing its fallback clip");
            for (int i = 0; i < 15; ++i)
                scripts.step(0.05);
            require(number(actor, "Health") == 98, "Natural attack key applied a second hit during casting");
            return;
        }
        for (int i = 0; i < 9; ++i)
            scripts.step(0.05);
        require(number(actor, "Health") == 100, "AI cast before release");
        scripts.step(0.05);
        scripts.step(0.05);
        require(number(actor, "Health") == 98 && number(creature, "Magicka") == 95,
            "AI did not release its spell once using its own magic skill");

        // Retreat after release, but stay within touch reach. The caster should
        // close the gap while the rest of the clip plays, without casting again.
        actor->mState.mPosition.mX -= 64;
        const auto start = creature->mState.mPosition.mX;
        for (int i = 0; i < 5; ++i)
            scripts.step(0.05);
        require(creature->mState.mPosition.mX < start && creature->mState.mAttributes.contains("CastSpell"),
            "AI waited for the cast animation to finish before closing on the target");
        require(number(actor, "Health") == 98 && number(creature, "Magicka") == 95
                && !creature->mState.mAttributes.contains("AttackPhase"),
            "AI started a second attack during spell recovery");
        graph.setAttribute(creature, "PlayerMagicDisabled", true, true);
        for (int i = 0; i < 19; ++i)
            scripts.step(0.05);
        require(!creature->mState.mAttributes.contains("CastSpell"), "Cast presentation outlived the animation");
        require(std::get<std::string>(actor->mState.mAttributes.at("LoopingMagicEffects")) == "Shield",
            "The longer of two identical effects should keep the visual alive");
        for (int i = 0; i < 20; ++i)
            scripts.step(0.05);
        require(!actor->mState.mAttributes.contains("LoopingMagicEffects"), "Expired effect left a looping visual");

        std::vector<std::string> hits;
        for (const auto& event : graph.mReplication.mOutgoing)
            if (event.mName == "Numidium.MagicHit")
            {
                require(std::get<EventObject>(event.mArguments.at(0)).mId == actor->mState.mId,
                    "Magic impact delivered to the wrong actor");
                hits.push_back(std::get<std::string>(event.mArguments.at(1)));
            }
        require(hits == std::vector<std::string>{ "DamageHealth", "Shield", "Shield" },
            "Expected one hit per applied effect in order, excluding fully resisted effects and ticks");
    }

    void verifyAttackTiming()
    {
        auto content = arena();
        auto& catalog = content->mInventory;
        catalog.mRecords["record:blade"] = { .mKind = Kind::Weapon, .mRecord = "record:blade",
            .mStack = ItemStack{ .mWeight = 2, .mLegacy = { .mCondition = 100, .mType = 1 } } };
        catalog.mCombatStats["record:blade"] = { { "Type", 1.0 }, { "Condition", 100.0 }, { "Min", 1.0 },
            { "Max", 2.0 }, { "SlashMin", 8.0 }, { "SlashMax", 19.0 }, { "Speed", 1.0 } };
        catalog.mContents["record:player"].mEntries = { { "record:blade", 1 } };
        catalog.mContents["record:target"].mEntries = { { "record:blade", 1 } };
        catalog.mPlaced.front().mPosition = { 50, 0, 0 };
        catalog.mPlaced.push_back({ .mId = "503", .mKind = Kind::Creature, .mParent = "cell:Arena",
            .mRecord = "record:rat", .mModel = "r/rat.nif", .mPosition = { -50, 0, 0 }, .mNetworkId = 503 });
        catalog.mCombatStats["record:rat"] = { { "Combat", 150.0 }, { "Bipedal", false },
            { "Attack3Min", 9.0 }, { "Attack3Max", 9.0 } };

        int loads = 0;
        content->mLoadAnimationKeys = [&](std::string_view path) -> World::AnimationKeys {
            ++loads;
            if (path == "meshes/r/xrat.kf")
                return { .mGroups = { { "attack3", { { "start", 10.f }, { "hit", 10.5f }, { "stop", 11.f } } } },
                    .mEvents = { { 10.2f, "sound: growl" }, { 10.8f, "sound: swish" } } };
            return { .mGroups = { { "weapononehand", { { "slash start", 1.f }, { "slash min attack", 1.125f },
                { "slash max attack", 1.5f }, { "slash min hit", 1.625f }, { "slash hit", 2.f } } } } };
        };
        WorldSave save{ "attack-tests", { { "combat.esm" }, "Arena" } };
        auto scripts = std::make_shared<Bundle>();
        scripts->mContentNames.push_back("Morrowind.esm");
        scripts->mSources.push_back({ ScriptKind::Server, "attack.v2.lua", R"(
            local services = Numidium.Services
            services.PlayerService.PlayerAdded:Connect(function(player)
                local rat = services.WorldService:GetObjectById("503")
                rat:GetAttributeChangedSignal("TestAttack"):Connect(function()
                    assert(services.CombatService:Attack(rat, player.Actor))
                end)
            end)
        )" });
        WorldSession world({}, DoorState{ 502 }, {}, scripts, {}, content);
        auto store = std::make_unique<WorldStore>(save, world);
        world.startObjects();
        restoreInventories(store->data(), world);
        SessionScripts runtime(world, SessionMode::Private);
        const auto* player = world.createCharacter(AccountId::generate(), "Fighter");
        world.addPlayer(*player);
        auto graph = world.graph();
        auto fighter = graph->find("actor:" + std::to_string(player->mActor.mId));
        auto npc = graph->find("500");
        auto rat = graph->find("503");
        fighter->mState.mRotation.mZ = east;
        rat->mState.mRotation.mZ = east;
        auto blade = graph->find("stack:1");
        const auto advance = [&](int ticks) {
            for (int i = 0; i < ticks; ++i)
                runtime.step(0.05);
        };
        const auto equip = [&](InventoryAction action) {
            require(world.inventory().execute(fighter->mState.mId, { .mAction = action, .mTarget = blade->mState.mId,
                .mSlot = "CarriedRight", .mRevision = blade->mState.mRevision }, true), "Weapon change failed");
        };
        const auto begin = [&] {
            graph->mCombatInputs.emplace_back(fighter, CombatRequest{ 1, CombatAction::BeginAttack, "best" });
            advance(1);
            require(fighter->mState.mAttributes.at("AttackType") == Value(std::string("slash")),
                "Best attack did not use the strongest damage range");
        };

        graph->setAttribute(fighter, "FortifyAttack", 200., true);
        equip(InventoryAction::Equip);
        graph->setAttribute(fighter, "InventoryMenuEnabled", false, true);
        graph->setAttribute(fighter, "Stance", std::string("Weapon"), true);
        graph->mCombatInputs.emplace_back(fighter, CombatRequest{ 1, CombatAction::BeginAttack, "best" });
        advance(1);
        require(fighter->mState.mAttributes.at("Stance") == Value(std::string("Nothing"))
                && fighter->mState.mAttributes.at("CombatAccepted") == Value(false)
                && !fighter->mState.mAttributes.contains("AttackPhase"),
            "Character creation allowed a weapon stance or attack");
        graph->setAttribute(fighter, "InventoryMenuEnabled", true, true);
        begin();
        equip(InventoryAction::Unequip);
        advance(1);
        require(!fighter->mState.mAttributes.contains("AttackPhase"), "Weapon swap preserved a charged attack");
        equip(InventoryAction::Equip);
        begin();
        advance(13);
        graph->mCombatInputs.emplace_back(fighter, CombatRequest{ 2, CombatAction::ReleaseAttack, {} });
        advance(9);
        require(number(npc, "Health") == 100, "Damage preceded the KF hit marker");
        advance(4);
        require(number(npc, "Health") < 90, "Charged slash failed");
        graph->setAttribute(fighter, "Sanctuary", 300., true);
        bool windingUp = false;
        bool released = false;
        for (unsigned tick = 0; tick < 100 && !released; ++tick)
        {
            advance(1);
            const auto& attrs = npc->mState.mAttributes;
            if (!attrs.contains("AttackPhase"))
                continue;
            windingUp |= attrs.at("AttackPhase") == Value(std::string("Windup"));
            released = attrs.at("AttackPhase") == Value(std::string("Strike"));
        }
        require(graph->equipped("500", "CarriedRight") && windingUp && released && number(npc, "AttackStrength") >= 0
                && number(npc, "AttackStrength") <= 1,
            "Armed NPC did not wind up and release an attack");
        graph->setAttribute(npc, "Disabled", true, true);
        graph->setAttribute(fighter, "Sanctuary", 0., true);
        graph->setAttribute(rat, "TestAttack", true, true);
        advance(1);
        require(rat->mState.mAttributes.at("Animation") == Value(std::string("attack3")),
            "Creature used a missing animation");
        advance(8);
        require(number(fighter, "Health") == 100, "Creature damage preceded the hit key");
        require(countSounds(*graph, "growl") == 1 && countSounds(*graph, "swish") == 0,
            "Creature attack sounds did not follow their keys");
        advance(4);
        require(number(fighter, "Health") < 95, "Creature attack used the wrong damage range");
        advance(5);
        require(countSounds(*graph, "swish") == 1, "Lost the creature's follow-through sound");
        require(loads == 2, "Keyframe data was not shared between attacks");

        store->saveChanges(world);
        store.reset();
        save.mConfig.mWorldId = world.identity().mId;
        WorldSession resumed({}, DoorState{ 502 }, {}, std::make_shared<Bundle>(), {}, content);
        WorldStore restored(save, resumed);
        resumed.startObjects();
        restoreInventories(restored.data(), resumed);
        const auto equipped = resumed.graph()->equipped("500", "CarriedRight");
        require(equipped && equipped->mState.mRecord == "record:blade", "NPC lost its weapon on reload");
    }

    void verifyCombat(SessionMode mode)
    {
        const auto content = arena();
        auto scripts = std::make_shared<Bundle>();
        // Exercise the same combat assertions with both content and script-authored magic.
        if (mode == SessionMode::Multiplayer)
        {
            scripts->mContentNames.push_back("Morrowind.esm");
            auto records = std::make_shared<RecordCatalog>();
            for (const auto* id : { "Chameleon", "RestoreHealth", "DamageHealth" })
                records->insert({ &MorrowindRecords::MagicEffect, id });
            records->insert({ &MorrowindRecords::Clothing, "ring", "Ring", {}, { { "Weight", 0. } } });
            scripts->mRecords = records;
            content->mInventory.mContents["record:player"].mEntries.clear();
            content->mInventory.mEnchantments.erase("record:ring");
            scripts->mSources.push_back({ ScriptKind::Server, "magic.v2.lua", R"(
                local services = Numidium.Services
                local records = Numidium.Morrowind.Records
                services.PlayerService.PlayerAdded:Connect(function(player)
                    if records.Spells:Get("test:veil") then
                        return
                    end

                    local spell = records.Spells:CreateDraft()
                    spell.RecordId = "test:veil"
                    spell.Name = "Veil"
                    spell.Cost = 5
                    spell.Effects:Add(records.MagicEffects:Get("Chameleon"), {Duration = 1, Min = 40, Max = 40})
                    assert(services.CombatService:LearnSpell(player.Actor, records.Spells:Create(spell)))

                    local medicine = records.Potions:CreateDraft()
                    medicine.Name = "Medicine"
                    medicine.Effects:Add(records.MagicEffects:Get("RestoreHealth"), {Min = 5, Max = 5})
                    local potion = records.Potions:Create(medicine)
                    assert(services.InventoryService:Execute(player.Actor, "Create", potion.RecordId))

                    local burst = records.Enchantments:CreateDraft()
                    burst.Type = Numidium.Morrowind.Enum.EnchantmentType.WhenUsed
                    burst.Cost = 6
                    burst.Charge = 6
                    burst.Effects:Add(records.MagicEffects:Get("DamageHealth"), {
                        Range = Numidium.Morrowind.Enum.EffectRange.Touch, Area = 5, Min = 3, Max = 3,
                    })
                    local ring = records.Clothing:CreateDraft(records.Clothing:Get("ring"))
                    ring.Enchantment = records.Enchantments:Create(burst)
                    local item = records.Clothing:Create(ring)
                    assert(services.InventoryService:Execute(player.Actor, "Create", item.RecordId))
                end)
            )", "test" });
        }
        scripts->mSources.push_back({ ScriptKind::Server, "combat.v2.lua", R"(
            local services = Numidium.Services
            local combat = services.CombatService
            assert(combat and not combat.RequestAttack)
            services.TimeService:Delay(0.05, function()
                local actor = services.PlayerService:GetPlayers()[1].Actor
                combat:UseSkill(actor, "Alchemy", 1)
                combat:UseSkill(actor, "Alchemy", 1)
            end)
            services.TimeService:Delay(1, function()
                local actor = services.PlayerService:GetPlayers()[1].Actor
                combat:ServeJail(actor, 1)
            end)
        )", "test" });
        const auto account = AccountId::generate();
        WorldSave save{ "combat-tests", { { "combat.esm" }, "Arena" } };
        WorldSession world({}, DoorState{ 502 }, {}, scripts, {}, content);
        std::optional<WorldStore> store(std::in_place, save, world);
        world.startObjects();
        restoreInventories(store->data(), world);
        SessionScripts session(world, mode);
        const auto* player = world.createCharacter(account, "Mage");
        const auto character = player->mCharacter;
        store->saveRoster(world, account);
        world.addPlayer(*player);
        const auto actor = world.graph()->find("actor:" + std::to_string(player->mActor.mId));
        actor->mState.mRotation.mZ = east;
        const auto cast = [&](std::string id) {
            world.graph()->mCombatInputs.emplace_back(actor, CombatRequest{ 1, CombatAction::Cast, id });
            session.step(0.05);
        };
        world.graph()->setAttribute(world.graph()->find("502"), "Locked", true, true);
        cast("unknown");
        require(number(actor, "Magicka") == 90, "Unknown spell was charged");
        require(number(actor, "Alchemy") == 2, "Two half gains did not advance one skill");
        require(number(actor, "LevelProgress") == 1, "Major skill failed to advance level progress");
        cast("bolt");
        cast("bolt");
        require(number(actor, "Magicka") == 85, "Spell cost or cooldown was incorrect");
        require(number(world.graph()->find("500"), "Health") == 100, "Projectile hit on launch");
        store->saveChanges(world);
        store.reset();

        save.mConfig.mWorldId = world.identity().mId;
        WorldSession resumed({}, DoorState{ 502 }, {}, scripts, {}, content);
        WorldStore restored(save, resumed);
        resumed.startObjects();
        restoreInventories(restored.data(), resumed);
        SessionScripts runtime(resumed, mode);
        const auto* selected = resumed.selectCharacter(account, character);
        resumed.addPlayer(*selected, false);
        require(restoreCharacterInventory(restored.data(), resumed, *selected), "Lost equipment on restore");
        const auto graph = resumed.graph();
        const auto mage = graph->find("actor:" + std::to_string(selected->mActor.mId));
        const auto npc = graph->find("500");
        // The target can pursue and retaliate. Keep random melee hits out of the spell damage assertions.
        require(mage->mMechanics.contains("Pending1") && mage->mMechanics.at("Pending1").at("WorldScoped") == Value(true),
            "Lost world-scoped magic projectile across a save and reload");
        graph->setAttribute(mage, "Sanctuary", 100.0, true);
        const auto advance = [&](int count) {
            for (int i = 0; i < count; ++i)
                runtime.step(0.05);
        };
        advance(60);
        // Jail can affect any skill. The saved Alchemy increase and one random penalty cancel in total.
        const auto& bag = graph->find("inventory:" + mage->mState.mId)->mPrivate;
        double total = 0;
        for (const auto& [key, value] : bag)
            if (key.starts_with("Skill:"))
                total += std::get<double>(value);
        require(total == 0 && number(mage, "Alchemy") == 1 + std::get<double>(bag.at("Skill:Alchemy"))
                && number(mage, "LevelProgress") == 1,
            "Jail penalty or saved level progress was incorrect");
        require(number(mage, "Magicka") == 85, "Lost caster's saved magicka");
        require(std::abs(number(npc, "Health") - 90) < 0.001, "Lost or repeated resisted damage on restore");
        // Supply the two lockable shapes without introducing a movement floor into this fixture.
        auto locks = std::make_shared<Physics::Scene>(Physics::Geometry{ box(501, { 0, 50, 70 }),
            box(502, { 0, -50, 70 }) });
        graph->mCellCasts["cell:Arena"] = [locks](const Physics::Query& query) { return locks->cast(query); };
        graph->find("501")->mState.mPosition = { 0, 50, 0 };
        graph->find("502")->mState.mPosition = { 0, -50, 0 };
        const auto invoke = [&](CombatAction action, std::string source) {
            graph->mCombatInputs.emplace_back(mage, CombatRequest{ 2, action, std::move(source) });
            advance(1);
        };
        invoke(CombatAction::Attack, {});
        require(mage->mState.mAttributes.at("Animation") == LuaV2::Value(std::string("handtohand"))
                && !mage->mPrivate.contains("Marker"),
            "An untargeted swing should animate without generating a hit");
        advance(14);
        require(!mage->mState.mAttributes.contains("Animation") && std::abs(number(npc, "Health") - 90) < 0.001,
            "An untargeted swing did not expire cleanly");
        invoke(CombatAction::BeginAttack, "thrust");
        advance(2);
        require(number(mage, "AttackSpeed") == 1 && mage->mState.mAttributes.at("AttackPhase") == Value(std::string("Windup")),
            "Actor Speed changed the unarmed animation rate");
        advance(23);
        require(mage->mState.mAttributes.at("AttackPhase") == Value(std::string("Hold"))
            && mage->mState.mAttributes.at("AttackType") == Value(std::string("thrust")),
            "Held attack repeated or lost its direction");
        invoke(CombatAction::CancelAttack, {});
        require(!mage->mState.mAttributes.contains("AttackPhase"), "Cancel left a held attack");
        invoke(CombatAction::BeginAttack, "slash");
        graph->setAttribute(mage, "Stagger", 0.2, true);
        advance(6);
        require(!mage->mState.mAttributes.contains("AttackPhase"), "Stagger did not interrupt attack");
        graph->mCombatInputs.emplace_back(mage, CombatRequest{ 3, CombatAction::BeginAttack, "chop" });
        graph->mCombatInputs.emplace_back(mage, CombatRequest{ 4, CombatAction::ReleaseAttack, {} });
        advance(4);
        require(number(mage, "AttackStrength") == 0, "Same-tick release was lost or charged");
        advance(12);
        require(!mage->mState.mAttributes.contains("AttackPhase"), "Tap did not finish recovery");

        invoke(CombatAction::BeginAttack, "slash");
        advance(10);
        invoke(CombatAction::ReleaseAttack, {});
        advance(1);
        invoke(CombatAction::BeginAttack, "thrust");
        const auto& attributes = mage->mState.mAttributes;
        require(attributes.at("AttackPhase") == Value(std::string("Strike"))
                && attributes.at("AttackType") == Value(std::string("slash")),
            "A second press replaced the committed swing");
        advance(5);
        require(attributes.at("AttackPhase") == Value(std::string("Recovery")), "The second press skipped recovery");
        advance(5);
        require(attributes.at("AttackPhase") == Value(std::string("Windup"))
                && attributes.at("AttackType") == Value(std::string("thrust")) && !attributes.contains("AttackStrength"),
            "Holding through recovery did not start a fresh wind-up");
        advance(15);
        require(attributes.at("AttackPhase") == Value(std::string("Hold")), "Follow-up did not wait for release");
        invoke(CombatAction::ReleaseAttack, {});
        advance(6);
        require(attributes.at("AttackPhase") == Value(std::string("Recovery")), "Follow-up did not strike");
        invoke(CombatAction::BeginAttack, "chop");
        invoke(CombatAction::CancelAttack, {});
        require(attributes.at("AttackPhase") == Value(std::string("Recovery")), "Cancel interrupted recovery");
        invoke(CombatAction::BeginAttack, "slash");
        invoke(CombatAction::ReleaseAttack, {});
        advance(12);
        require(!attributes.contains("AttackPhase"), "Releasing before recovery ended left a queued swing");

        invoke(CombatAction::Cast, mode == SessionMode::Multiplayer ? "test:veil" : "veil");
        require(number(mage, "Chameleon") == 40, "Missing active Chameleon");
        advance(21);
        require(number(mage, "Chameleon") == 0, "Timed effect did not expire");
        mage->mState.mRotation.mZ = 0;
        invoke(CombatAction::Cast, "open");
        require(graph->find("501")->mState.mAttributes.at("Locked") == LuaV2::Value(false), "Open failed");
        advance(21);
        const auto activate = [&] {
            return resumed.activate(selected->mActor.mId, { 502, 0, 1 }, runtime.activation());
        };
        require(activate() == ActivationDecision::Reject, "Restored locked door allowed activation");
        mage->mState.mRotation.mZ = east * 2;
        invoke(CombatAction::Cast, "open");
        require(activate() == ActivationDecision::Standard && resumed.door().mOpen, "Open did not unblock door");
        advance(21);
        mage->mState.mRotation.mZ = east;
        npc->mState.mPosition.mX = 60;
        graph->setAttribute(npc, "Reflect", 100.0, true);
        invoke(CombatAction::Cast, "touch");
        require(number(mage, "Health") == 98, "Reflected damage did not return to caster");
        advance(21);
        graph->setAttribute(npc, "SpellAbsorption", 100.0, true);
        graph->setAttribute(npc, "Magicka", 10.0, true);
        invoke(CombatAction::Cast, "touch");
        require(number(npc, "Magicka") == 15 && number(mage, "Health") == 98, "Spell was not absorbed exactly once");
        advance(21);
        const auto medicine = graph->find("stack:1");
        require(medicine && resumed.inventory().execute(mage->mState.mId,
                    { .mAction = InventoryAction::Use, .mTarget = medicine->mState.mId,
                        .mRevision = medicine->mState.mRevision }, false), "Failed to consume medicine");
        advance(1);
        require(number(mage, "Health") == 100 && !medicine->mValid, "Consumed medicine did not heal");
        graph->setAttribute(npc, "Reflect", 0.0, true);
        graph->setAttribute(npc, "SpellAbsorption", 0.0, true);
        invoke(CombatAction::Enchantment, "stack:2");
        require(number(mage, "Health") == 97 && std::abs(number(npc, "Health") - 87) < 0.001,
            "Enchanted area effect missed its target or bystander");
        advance(21);
        invoke(CombatAction::Enchantment, "stack:2");
        require(number(mage, "Health") == 97 && graph->find("stack:2")->mState.mStack->mLegacy.mCharge == 0,
            "Depleted item was used twice");

        graph->setAttribute(mage, "FortifyAttack", 100.0, true);
        graph->setAttribute(npc, "Health", 0.1, true);
        graph->setAttribute(npc, "Fatigue", 1.0, false);
        invoke(CombatAction::BeginAttack, "chop");
        advance(20);
        require(number(npc, "Health") > 0 && !npc->mState.mAttributes.contains("KnockedDown"),
            "Held punch hit before release");
        invoke(CombatAction::ReleaseAttack, {});
        advance(1);
        require(number(mage, "AttackStrength") == 1 && number(npc, "Health") > 0, "Full charge was lost");
        advance(11);
        require(number(npc, "Health") > 0 && npc->mState.mAttributes.contains("KnockedDown"),
            "First punch should exhaust a standing target");
        invoke(CombatAction::Attack, {});
        require(number(npc, "Health") > 0, "Melee damage ignored windup");
        advance(7);
        require(number(npc, "Health") == 0 && npc->mState.mAttributes.at("Dead") == LuaV2::Value(true),
            "Lethal hit did not kill target");
        require(graph->find("simulation")->mMechanics.at("Deaths").at("target") == LuaV2::Value(1.),
            "A lethal hit must increment the world death count once");
    }
}

void verifyCombatRules()
{
    const auto packet = Network::makeCombatRequest({ 1, LuaV2::CombatAction::Cast, "test" });
    require(Network::readCombatRequest(packet).has_value(), "Combat request failed to round trip");
    require(!Network::readCombatRequest(std::span(packet).first(packet.size() - 1)), "Truncated combat request accepted");
    require(Network::readCombatRequest(Network::makeCombatRequest({ 2, LuaV2::CombatAction::Attack, {} })).has_value(),
        "Missing untargeted swing");
    require(!Network::readCombatRequest(Network::makeCombatRequest({ 3, LuaV2::CombatAction::Cast, {} })),
        "Accepted a cast without a spell");
    auto forged = packet;
    forged.push_back(1);
    require(!Network::readCombatRequest(forged), "A client appended a target to a spell request");
    require(!Network::readCombatRequest(Network::makeCombatRequest({ 5, LuaV2::CombatAction::ReleaseAttack, "1" })),
        "Accepted client-supplied strength");
    verifyTelekinesis(Network::SessionMode::Private);
    verifyTelekinesis(Network::SessionMode::Multiplayer);
    verifyMapMagic(Network::SessionMode::Private);
    verifyMapMagic(Network::SessionMode::Multiplayer);
    verifyAmbientGreetings(Network::SessionMode::Private);
    verifyAmbientGreetings(Network::SessionMode::Multiplayer);
    verifyMeleeReach();
    verifyJailReport("Alchemy", 16, "Alchemy:16:13");
    verifyJailReport("Sneak", 98, "Sneak:98:100");
    verifyJailReport("Security", 100, "");
    verifyInterception();
    verifyLockedSounds(Network::SessionMode::Private);
    verifyLockedSounds(Network::SessionMode::Multiplayer);
    verifyDialogueFilters();
    verifyDisposition();
    verifyPersuasionOutcomes();
    verifyCombatFacing();
    for (auto outcome : { ArrestOutcome::Pay, ArrestOutcome::Jail, ArrestOutcome::Resist, ArrestOutcome::ScriptedResist,
             ArrestOutcome::ScriptedJail, ArrestOutcome::InterruptedJail, ArrestOutcome::ReconnectedJail })
    {
        verifyCivilianArrest(Network::SessionMode::Private, outcome);
        verifyCivilianArrest(Network::SessionMode::Multiplayer, outcome);
    }
    verifyConcurrentArrests(false);
    verifyConcurrentArrests(true);
    verifyGuardAssault(Network::SessionMode::Private);
    verifyGuardAssault(Network::SessionMode::Multiplayer);
    verifyAssaultWitness();
    verifySneakAttack();
    verifyAttackTiming();
    verifyWeaponResistance(0, {}, true);
    verifyWeaponResistance(0, {}, true, true);
    verifyWeaponResistance(1, {}, false);
    verifyWeaponResistance(2, {}, false);
    verifyWeaponResistance(0, "enchanted", false);
    verifyCombatDecisions(Network::SessionMode::Private);
    verifyCombatDecisions(Network::SessionMode::Multiplayer);
    verifyCombatScroll();
    verifyCombatSummoning();
    verifyRangedTargetSelection();
    verifyCreatureWeaponSkill(0);
    verifyCreatureWeaponSkill(1);
    verifyRangedMovement(9, Network::SessionMode::Private, RangedScenario::Spear);
    verifyRangedMovement(9, Network::SessionMode::Private, RangedScenario::Wall);
    verifyRangedMovement(9, Network::SessionMode::Private, RangedScenario::Cliff);
    for (const auto mode : { Network::SessionMode::Private, Network::SessionMode::Multiplayer })
    {
        for (const int type : { 9, 10, 11 })
            verifyRangedMovement(type, mode);
        verifyWeaponSwitching(mode);
        verifyWeaponReplacement(mode, -east, 0);
        verifyWeaponReplacement(mode, east, -0.45f);
        verifyWeaponReplacement(mode, -2.4f, 0.25f);
        verifyArcherLoot(mode);
        verifyMeleeMovement(Kind::NPC, mode);
        verifyMeleeMovement(Kind::Creature, mode);
    }
    verifyCorpseLoot();
    verifyPlayerCast(Network::SessionMode::Private);
    verifyPlayerCast(Network::SessionMode::Multiplayer);
    verifyActorCast(Kind::Creature);
    verifyActorCast(Kind::Creature, true);
    verifyActorCast(Kind::NPC);
    verifyCombat(Network::SessionMode::Private);
    verifyCombat(Network::SessionMode::Multiplayer);
}

// Optional installed-data check for actor tracks composed with a bow's embedded animation.
void verifyAnimationAttachments(const char* config)
{
    const auto loaded = Network::Content::loadWorld(Network::Content::readConfig(config));
    const auto& content = loaded.worldContent();
    for (const std::string base : { "base_anim", "r/skeleton", "base_anim.1st" })
    {
        const auto path = base == "r/skeleton" ? "meshes/r/xskeleton.kf" : "meshes/x" + base + ".kf";
        auto keys = content->mLoadAnimationKeys(path);
        if (base != "r/skeleton")
        {
            const auto& cast = keys.mGroups.at("spellcast");
            for (const std::string range : { "self", "touch", "target" })
            {
                const auto start = cast.at(range + " start");
                const auto release = cast.at(range + " release");
                const auto stop = cast.at(range + " stop");
                require(start < release && release <= stop, "Invalid installed spell release key");
                std::cout << path << ' ' << range << " release " << release - start << " / " << stop - start << '\n';
            }
        }
        if (!keys.mGroups.contains("bowandarrow"))
            keys = content->mLoadAnimationKeys("meshes/xbase_anim.kf");
        const auto model = path.substr(0, path.size() - 3) + ".nif";
        const auto& shot = keys.mGroups.at("bowandarrow");
        const auto sample = [&](float time) {
            auto point = keys.mSampleAttachment(time, model, "Bip01 Arrow", {}, {}, 0);
            float start = time;
            for (const auto& [name, key] : shot)
                start = std::min(start, key);
            for (auto bone : { "Weapon Bone Left", "Weapon Bone" })
                if (!point)
                    point = keys.mSampleAttachment(time, model, bone, "meshes/w/w_longbow.nif", "ArrowBone", time - start);
            return point;
        };
        const auto release = sample(shot.at("shoot release"));
        require(release.has_value(), "Missing installed bow attachment");
        std::cout << model << " release " << release->mX << ' ' << release->mY << ' ' << release->mZ << std::endl;
        require(release != sample(shot.at("shoot start")), "Animation did not move the attachment");
        require(!keys.mSampleAttachment(0, model, "missing", {}, {}, 0), "Missing bone resolved");
    }
    verifyWeaponReplacement(SessionMode::Private, -east, 0, content.get());
    verifyWeaponReplacement(SessionMode::Multiplayer, -east, 0, content.get(), true);
}

// Run the same authoritative scripts and movement requests used by a private game.
// The plates are passive observers. Neither flag changes the geometry or the actor.
void verifyGameplayContacts(const char* config)
{
    const auto directory = std::filesystem::path(__FILE__).parent_path() / "physicsparity" / "references";
    if (!config)
    {
        std::ifstream reference(directory / "crossing.txt");
        auto content = std::make_shared<EsmLoader::WorldContent>();
        content->mCellName = "Crossing";
        content->mDoorPosition.pos[0] = -64;
        content->mDoorPosition.pos[1] = -64;
        for (unsigned i = 0; i < 2; ++i)
        {
            auto plate = box(601 + i, { 0, i ? 128.f : -128.f, -4 });
            auto shape = std::make_shared<Resource::CollisionShape>();
            shape->mRoot = Physics::Box{ { 256, 128, 4 } };
            plate.mShape = shape;
            content->mGeometry.push_back(plate);
            const std::string record = i ? "record:plateb" : "record:platea";
            ObjectState state{ .mId = std::to_string(601 + i), .mKind = Kind::Activator, .mParent = "cell:Crossing",
                .mRecord = record, .mPosition = { 0, i ? 32.f : -32.f, -4 }, .mNetworkId = 601 + i };
            content->mInventory.mRecords[record] = state;
            content->mInventory.mPlaced.push_back(state);
        }
        content->mScripts.mRecords = { "platea", "plateb" };
        content->mScripts.mGlobals["ona"] = { 's', 0 };
        content->mScripts.mGlobals["onb"] = { 's', 0 };
        content->mScripts.mScripts["main"] = R"(begin main
            set ona to platea->GetStandingPC
            set onb to plateb->GetStandingPC
        end)";
        WorldSession world({}, DoorState{}, {}, std::make_shared<Bundle>(), {}, content);
        world.startObjects();
        SessionScripts runtime(world, SessionMode::Private);
        world.prepareSpawn(runtime.movement());
        const auto* player = world.createCharacter(AccountId::generate(), "Walker");
        world.addPlayer(*player);
        runtime.initializePlayer(player->mCharacter);
        const auto& actor = player->mActor;
        const auto node = world.graph()->find("player:" + std::to_string(actor.mId));
        unsigned seen = 0;
        for (int tick = 0; tick < 36; ++tick)
        {
            const MovementIntent intent{ actor.mMovementSequence + 1, { .mForward = 1 } };
            world.stepPlayer(actor.mId, intent, runtime.movement(), movementSeconds);
            runtime.step(movementSeconds);
            const int a = world.graph()->mReadGlobal(node, "ona") == 1;
            const int b = world.graph()->mReadGlobal(node, "onb") == 1;
            seen |= 1u << (2 * a + b);
            std::ostringstream row;
            row << "crossing " << tick << ' ' << actor.mX << ' ' << actor.mY << ' ' << actor.mZ << ' '
                      << actor.mGrounded << ' ' << a << ' ' << b;
            std::cout << row.str() << '\n';
            std::string expected;
            require(std::getline(reference, expected) && expected == row.str(), "Crossing pose or trigger changed");
        }
        require((seen & 6) == 6, "Both floor triggers must fire independently");
        return;
    }

    const auto loaded = Network::Content::loadWorld(Network::Content::readConfig(config));
    const auto& cell = loaded.worldContent();
    require(cell && !cell->mGeometry.empty(), "Missing installed cell");
    Physics::Scene scene(cell->mGeometry);
    std::cout << std::setprecision(9);
    const auto swing = [&](unsigned anchor, Physics::Point feet, float yaw, bool clear) {
        auto content = arena();
        content->mInventory.mPlaced.resize(1);
        auto& target = content->mInventory.mPlaced.front();
        target.mPosition = { feet.mX + 64 * std::sin(yaw), feet.mY + 64 * std::cos(yaw), feet.mZ };
        WorldSession world({}, DoorState{ 502 }, {}, std::make_shared<Bundle>(), {}, content);
        world.startObjects();
        auto& graph = *world.graph();
        SessionScripts runtime(world, SessionMode::Private);
        const auto id = world.createCharacter(AccountId::generate(), "Fighter")->mActor.mId;
        world.addPlayer(world.players().at(id));
        const auto actor = graph.find("actor:" + std::to_string(id));
        actor->mState.mPosition = { feet.mX, feet.mY, feet.mZ };
        actor->mState.mRotation.mZ = yaw;
        graph.mActiveCells.insert(actor->mState.mParent);
        graph.setAttribute(actor, "FortifyAttack", 200., true);
        unsigned casts = 0;
        unsigned obstacle = 0;
        world.inventory().mCellLineOfSight = [&](const ObjectState&, Point a, Point b, std::uint32_t id) {
            ++casts;
            const auto hit = clear ? std::optional<Physics::Hit>() : scene.cast({ a, b });
            obstacle = hit ? hit->mBodyId.value_or(0) : 0;
            return !hit || obstacle == id;
        };
        graph.mCombatInputs.emplace_back(actor, CombatRequest{ 1, CombatAction::Attack, {} });
        for (int i = 0; i < 20; ++i)
            runtime.step(0.05);
        const bool struck = std::ranges::any_of(graph.mReplication.mOutgoing, [](const auto& event) {
            return event.mName == "Numidium.CombatOutcome" && event.mArguments.size() == 3
                && std::get<EventObject>(event.mArguments[0]).mId == "500";
        });
        // The original pose files used a swept sphere. Check these same poses against
        // the expected eye-to-eye segment for the two 120-unit test actors.
        const auto& end = target.mPosition;
        const bool visible = clear || scene.hasLineOfSight({ feet.mX, feet.mY, feet.mZ + 114 },
            { end.mX, end.mY, end.mZ + 114 }, target.mNetworkId);
        require(casts && struck == visible, "Melee contact disagreed with the unobstructed eye segment");
        const auto overlaps = [&](const auto& p) {
            const Physics::Point center{ p.mX, p.mY, p.mZ + 60 };
            return bool(scene.cast({ center, center, 16, 120, true, true }));
        };
        const bool embedded = overlaps(feet);
        const bool blocked = overlaps(target.mPosition);
        std::cout << "swing " << anchor << ' ' << clear << ' ' << feet.mX << ' ' << feet.mY << ' ' << feet.mZ
                  << ' ' << yaw << " overlap=" << embedded << blocked
                  << " obstacle=" << obstacle << " reached=" << struck << '\n';
        return struck;
    };
    // Replay identical poses, including ground approaches and deliberately embedded origins.
    std::ifstream inputs(directory / (cell->mLand ? "seyda-melee.txt" : "census-melee.txt"));
    unsigned anchor = 0;
    bool clear = false;
    Physics::Point feet;
    float yaw = 0;
    std::string overlap, obstacle, reached;
    unsigned total = 0;
    unsigned changed = 0;
    while (inputs >> anchor >> clear >> feet.mX >> feet.mY >> feet.mZ >> yaw >> overlap >> obstacle >> reached)
    {
        changed += swing(anchor, feet, yaw, clear) != (reached == "reached=1");
        ++total;
    }
    std::cout << "Melee outcome changes " << changed << '/' << total << '\n';
    require(inputs.eof() && total == (cell->mLand ? 137u : 75u), "Missing melee poses");
}
