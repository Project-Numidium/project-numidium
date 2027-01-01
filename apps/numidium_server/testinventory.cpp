#include <components/esmloader/worldcontent.hpp>
#include <components/luav2/bundle.hpp>
#include <components/luav2/morrowindrecords.hpp>
#include <components/network/client.hpp>
#include <components/network/inventoryprotocol.hpp>
#include <components/network/inventorysave.hpp>
#include <components/network/server.hpp>
#include <components/network/sessionscripts.hpp>

#include <chrono>
#include <thread>

namespace
{
    using namespace Network;
    using namespace LuaV2;
    using Action = InventoryAction;

    void require(bool ok, const char* message)
    {
        if (!ok)
            throw std::runtime_error(message);
    }

    WorldSession fixture(const Content::Config& config, bool withGuard = false, std::shared_ptr<Bundle> scripts = {},
        bool withServices = false, std::map<std::string, int> attributes = {})
    {
        auto interior = std::make_shared<EsmLoader::WorldContent>();
        interior->mCellName = config.mCell;
        interior->mScenery.push_back({ 989, ESM::RefId::stringRefId("wall"), {} });
        interior->mScenery.push_back({ 990, ESM::RefId::stringRefId("wall"), {} });
        auto& catalog = interior->mInventory;
        catalog.mPlaced.push_back({ .mId = "987",
            .mKind = Kind::NPC,
            .mName = "Trader",
            .mParent = "cell:" + config.mCell,
            .mRecord = "record:trader",
            .mNetworkId = 987,
            .mMorrowind = MorrowindActor{ .mFaction = "guild", .mFactionRank = 2, .mBaseDisposition = 50 } });
        if (withGuard)
        {
            catalog.mPlaced.front().mMorrowind->mClass = "guard";
            catalog.mCombatStats["record:trader"]["Alarm"] = 100.;
            catalog.mPlaced.push_back({ .mId = "evidence", .mKind = Kind::Container,
                .mParent = "cell:" + config.mCell, .mRecord = "record:stolen_goods" });
        }
        auto& greeting = interior->mDialogues[ESM::RefId::stringRefId("Greeting 1")];
        greeting.mType = ESM::Dialogue::Greeting;
        greeting.mInfo.emplace_back().mResponse = "A secret";
        greeting.mInfo.back().mResultScript = "Journal quest 50";
        greeting.mInfo.emplace_back().mResponse = "Welcome to the guild";
        auto& topic = interior->mDialogues[ESM::RefId::stringRefId("guild")];
        topic.mType = ESM::Dialogue::Topic;
        topic.mStringId = "guild";
        topic.mInfo.emplace_back().mResponse = "Friends";
        topic.mInfo.back().mFaction = ESM::RefId::stringRefId("guild");
        catalog.mRecords["record:crate"] = { .mKind = Kind::Container, .mName = "Crate",
            .mRecord = "record:crate", .mCapacity = 25 };
        catalog.mRecords["record:runner"] = { .mKind = Kind::NPC, .mName = "Runner", .mRecord = "record:runner" };
        catalog.mRecords["record:hat"] = { .mKind = Kind::Armor,
            .mName = "Hat",
            .mRecord = "record:hat",
            .mStack = ItemStack{ .mWeight = 4, .mLegacy = { .mCondition = 100, .mType = 0 } } };
        catalog.mRecords["record:plant"] = { .mKind = Kind::Ingredient,
            .mName = "Plant",
            .mRecord = "record:plant",
            .mStack = ItemStack{ .mWeight = 1 } };
        catalog.mPlaced.push_back({ .mId = "988",
            .mKind = Kind::NPC,
            .mName = "Merchant",
            .mParent = "cell:" + config.mCell,
            .mRecord = "record:merchant",
            .mNetworkId = 988,
            .mMorrowind = MorrowindActor{ .mBaseDisposition = 50, .mServices = 0x3E802 } });
        catalog.mActors["record:merchant"].mGold = 50;
        catalog.mActors["record:merchant"].mSpells.insert("heal");
        catalog.mRecords["record:player"] = { .mKind = Kind::NPC, .mRecord = "record:player",
            .mMorrowind = MorrowindActor{} };
        catalog.mActors["record:player"].mSpells.insert("light");
        catalog.mSpells["light"] = { "Light", 1 };
        catalog.mRecords["record:retort"] = { .mKind = Kind::Apparatus,
            .mName = "Retort",
            .mRecord = "record:retort",
            .mStack = ItemStack{ .mLegacy = { .mType = 3 } } };
        catalog.mRecords["record:mortar"] = { .mKind = Kind::Apparatus,
            .mName = "Mortar",
            .mRecord = "record:mortar",
            .mStack = ItemStack{ .mLegacy = { .mType = 0 } } };
        catalog.mRecords["record:hammer"] = { .mKind = Kind::Repair,
            .mName = "Hammer",
            .mRecord = "record:hammer",
            .mStack = ItemStack{ .mLegacy = { .mCondition = 2 } } };
        catalog.mRecords["record:gem"] = { .mKind = Kind::Miscellaneous,
            .mName = "Gem",
            .mRecord = "record:gem",
            .mStack = ItemStack{ .mLegacy = { .mSoul = "rat" } } };
        catalog.mRecords["record:misc_soulgem_azura"] = { .mKind = Kind::Miscellaneous,
            .mName = "Star",
            .mRecord = "record:misc_soulgem_azura",
            .mStack = ItemStack{ .mLegacy = { .mSoul = "rat" } } };
        catalog.mRecords["record:leaf"] = { .mKind = Kind::Ingredient,
            .mName = "Leaf",
            .mRecord = "record:leaf",
            .mStack = ItemStack{} };
        catalog.mRecords["record:root"] = { .mKind = Kind::Ingredient,
            .mName = "Root",
            .mRecord = "record:root",
            .mStack = ItemStack{} };
        catalog.mRecords["record:bud"] = { .mKind = Kind::Ingredient,
            .mName = "Bud",
            .mRecord = "record:bud",
            .mStack = ItemStack{} };
        catalog.mSpells["heal"] = { "Healing", 5 };
        catalog.mActors["record:merchant"].mSkills["Block"] = 25;
        catalog.mActors["record:player"].mSkills["Block"] = 2;
        catalog.mActors["record:player"].mSkills["Sneak"] = 15;
        catalog.mSkillUse["Sneak"] = 0.1;
        catalog.mActors["record:player"].mSkills["Armorer"] = 100;
        catalog.mActors["record:player"].mSkills["Alchemy"] = 100;
        catalog.mActors["record:player"].mSkills["Enchant"] = 110;
        catalog.mActors["record:player"].mAttributes = std::move(attributes);
        catalog.mActors["record:player"].mAttributes.try_emplace("Agility", 40);
        catalog.mGoverningAttributes["Block"] = "Agility";
        catalog.mSkillOrder = { "Block" };
        if (withServices)
        {
            catalog.mPlaced.back().mMorrowind->mOffersTravel = true;
            auto& trainer = catalog.mActors["record:merchant"];
            trainer.mTravel.push_back({ "Destination", { 32000, 0, 0 } });
            catalog.mSkillOrder = { "Sneak", "Block", "Alchemy", "Enchant" };
            trainer.mSkills["Sneak"] = 25;
            trainer.mSkills["Alchemy"] = 120;
            trainer.mSkills["Enchant"] = 1;
            catalog.mGoverningAttributes["Sneak"] = "Agility";
            catalog.mSkillUse["Specialization:Block"] = 0;
        }
        catalog.mRecords["record:gold_001"] = { .mKind = Kind::Miscellaneous,
            .mName = "Gold",
            .mRecord = "record:gold_001",
            .mStack = ItemStack{} };
        catalog.mValues["record:hat"] = 10;
        catalog.mContents["record:merchant"].mEntries = { { "record:hat", 1 } };
        catalog.mContents["record:chest"].mEntries = { { "record:loot", 1 }, { "record:plant", 4 } };
        catalog.mContents["record:loot"]
            = { .mEntries = { { "record:hat", 1, 1 }, { "record:plant", 1, 10 } }, .mLeveled = true };
        catalog.mPlaced.push_back({ .mId = "chest",
            .mKind = Kind::Container,
            .mParent = "cell:" + config.mCell,
            .mRecord = "record:chest",
            .mCapacity = 9 });
        catalog.mRecords["record:paper"] = { .mKind = Kind::Miscellaneous,
            .mName = "Paper",
            .mRecord = "record:paper",
            .mStack = ItemStack{} };
        for (int index = 0; index < 70; ++index)
        {
            auto state = catalog.mRecords.at("record:paper");
            state.mId = "paper:" + std::to_string(index);
            state.mParent = "cell:" + config.mCell;
            state.mAttributes["Index"] = double(index);
            catalog.mPlaced.push_back(std::move(state));
        }
        return WorldSession(Content::fingerprint(config.mContent), DoorState{}, {}, std::move(scripts), {}, interior);
    }

    ObjectPtr findItem(const World& world, const std::string& parent, const std::string& name)
    {
        for (const auto& [id, node] : world.objects())
            if (node->mState.mParent == parent && node->mState.mName == name)
                return node;
        return {};
    }

    std::shared_ptr<Bundle> recordFixture()
    {
        auto scripts = std::make_shared<Bundle>();
        scripts->mContentNames.push_back("Morrowind.esm");
        auto catalog = std::make_shared<RecordCatalog>();
        using namespace MorrowindRecords;
        catalog->insert({ &Static, "wall", "", "wall.nif" });
        catalog->insert({ &Container, "crate", "Crate", {}, { { "Capacity", 25. } } });
        catalog->insert({ &NPC, "runner", "Runner" });
        catalog->insert({ &Armor, "HAT", "Old name" });
        catalog->insert({ &Creature, "rat", "Rat", {}, { { "Soul", 10. } } });
        catalog->insert({ &Miscellaneous, "misc_soulgem_azura", "Star" });
        catalog->insert({ &Armor, "hat", "Hat", "hat.nif",
            { { "Type", 0. }, { "Weight", 4. }, { "Value", 10. }, { "Health", 100. }, { "EnchantCapacity", 30. } } });
        catalog->insert({ &Armor, "deleted", "Removed" });
        catalog->erase(Armor, "DELETED");
        catalog->insert({ &Repair, "hammer", "Hammer", {}, { { "Quality", 1. }, { "Uses", 2. } } });
        catalog->insert({ &Apparatus, "retort", "Retort", {}, { { "Quality", 1. }, { "Type", 3. } } });
        catalog->insert({ &Apparatus, "mortar", "Mortar", {}, { { "Quality", 2. }, { "Type", 0. } } });
        catalog->insert({ &MorrowindRecords::MagicEffect, "heal", "Potion", {},
            { { "SchoolId", std::string("Restoration") }, { "BaseCost", 1.1 }, { "Flags", 1600. } } });
        catalog->insert({ &MorrowindRecords::MagicEffect, "light", "Light", {},
            { { "SchoolId", std::string("Illusion") }, { "BaseCost", 1.1 }, { "Flags", 1856. } } });
        const Attributes healing{ { "EffectId", std::string("heal") }, { "SkillId", std::string{} },
            { "AttributeId", std::string{} }, { "Duration", 5. }, { "Min", 3. }, { "Max", 6. } };
        RecordDefinition ingredient{ &Ingredient, "plant", "Plant", {}, { { "Weight", 1. } } };
        ingredient.mRows["Effects"] = { healing };
        catalog->insert(ingredient);
        ingredient.mId = "leaf";
        ingredient.mName = "Leaf";
        catalog->insert(ingredient);
        ingredient.mRows["Effects"].front()["EffectId"] = std::string("light");
        ingredient.mId = "root";
        ingredient.mName = "Root";
        catalog->insert(ingredient);
        ingredient.mId = "bud";
        ingredient.mName = "Bud";
        catalog->insert(ingredient);
        RecordDefinition spell{ &Spell, "heal", "Healing", {}, { { "Cost", 5. }, { "Type", 0. }, { "Flags", 0. } } };
        spell.mRows["Effects"] = { healing };
        catalog->insert(spell);
        spell.mId = "light";
        spell.mName = "Light";
        spell.mFields["Cost"] = 1.;
        spell.mRows["Effects"][0]["EffectId"] = std::string("light");
        catalog->insert(spell);
        catalog->insert({ &Spell, "hat", "Not an item" });
        catalog->insert({ &Sound, "ambiguous", "Sound" });
        catalog->insert({ &Spell, "ambiguous", "Spell" });
        scripts->mRecords = std::move(catalog);
        return scripts;
    }

    void verifyContentMigration()
    {
        const auto fixtureWorld = [](bool changed) {
            auto cell = std::make_shared<EsmLoader::WorldContent>();
            cell->mCellName = "Home";
            auto& catalog = cell->mInventory;
            catalog.mRecords["record:player"] = { .mKind = Kind::NPC, .mRecord = "record:player" };
            catalog.mRecords["record:item"] = { .mKind = Kind::Miscellaneous, .mRecord = "record:item",
                .mStack = ItemStack{ .mCount = 1 } };
            const auto place = [&](std::uint32_t id) {
                auto item = catalog.mRecords.at("record:item");
                item.mNetworkId = id;
                item.mId = std::to_string(id);
                item.mParent = "cell:Home";
                catalog.mPlaced.push_back(std::move(item));
            };
            place(1);
            place(0x01000001);
            place(0x02000001);
            if (changed)
                place(2); // New placement in an updated base file.
            else
                catalog.mRecords["record:gone"] = { .mKind = Kind::Armor, .mRecord = "record:gone",
                    .mStack = ItemStack{ .mCount = 1 } };
            const std::uint32_t owner = changed ? 0x02000002 : 0x01000002;
            catalog.mPlaced.push_back({ .mId = std::to_string(owner), .mKind = Kind::Container,
                .mParent = "cell:Home", .mRecord = "record:crate", .mNetworkId = owner });
            return WorldSession({}, DoorState{}, {}, {}, {}, cell);
        };

        WorldSave save{ "migration-tests", { { "base.esm", "kept.esp", "gone.esp" }, "Home" } };
        auto world = fixtureWorld(false);
        const auto account = AccountId::generate();
        {
            WorldStore store(save, world);
            world.startObjects();
            restoreInventories(store.data(), world);
            const auto* player = world.createCharacter(account, "Customer");
            world.addPlayer(*player);
            auto& graph = *world.graph();
            graph.remove("1"); // Already looted.
            graph.find("16777217")->mState.mStack->mCount = 7;
            graph.find("16777217")->mState.mAttributes["ItemProperty:Test.Quality"] = 42.;
            graph.find("33554433")->mState.mStack->mCount = 9;
            graph.find("16777218")->mState.mAttributes["Opened"] = true;
            auto& services = graph.find("inventory:actor:" + std::to_string(player->mActor.mId))->mPrivate;
            services["Disposition:16777218"] = 45.;
            services["Disposition:33554434"] = 61.;
            graph.find("inventory:16777218")->mState.mResolved = true;
            auto item = world.inventory().prototype("record:gone");
            item.mId = "stack:gone";
            item.mParent = "inventory:actor:" + std::to_string(player->mActor.mId);
            item.mStack->mSlot = "Helmet";
            world.inventory().restore(std::move(item), {});
            store.saveChanges(world, true);
        }

        save.mConfig.mWorldId = world.identity().mId;
        save.mConfig.mContent = { "base.esm", "new.esp", "kept.esp" };
        const auto path = save.mUserData / "multiplayer" / "worlds" / save.mConfig.mWorldId->toString();
        const auto originalFiles = savedContentFiles(*readSave(path / "world.sqlite3"));
        {
            auto next = fixtureWorld(true);
            WorldStore abandoned(save, next);
            next.startObjects();
            abandoned.restoreState(next);
            // Simulate startup failure before the server publishes its working database.
        }
        require(savedContentFiles(*readSave(path / "world.sqlite3")) == originalFiles,
            "An abandoned migration changed the original database");

        // Read the migrated checkpoint again to catch double remapping or stale offline gear.
        for (int pass = 0; pass < 2; ++pass)
        {
            auto next = fixtureWorld(true);
            WorldStore store(save, next);
            next.startObjects();
            store.restoreState(next);
            store.finishRestore();
            auto& graph = *next.graph();
            require(!graph.find("1") && graph.find("2"), "Reintroduced loot or lost an added placement");
            require(graph.find("16777217") && graph.find("16777217")->mState.mStack->mCount == 1
                    && graph.find("33554433") && graph.find("33554433")->mState.mStack->mCount == 7,
                "Applied a removed plugin's stack to another plugin");
            require(graph.find("33554433")->mState.mAttributes.at("ItemProperty:Test.Quality") == Value(42.),
                "Stack property lost during SQLite save and plugin remapping");
            require(graph.find("33554434")->mState.mAttributes.contains("Opened")
                    && graph.find("inventory:33554434")->mState.mResolved,
                "Lost container state after load order change");
            const auto* player = next.selectCharacter(account, next.characters(account).front().mId);
            require(player != nullptr, "Missing migrated character");
            next.addPlayer(*player, false);
            require(restoreCharacterInventory(store.data(), next, *player) && !graph.find("stack:gone"),
                "Removed equipment survived migration");
            const auto& services = graph.find("inventory:actor:" + std::to_string(player->mActor.mId))->mPrivate;
            require(!services.contains("Disposition:16777218") && std::get<double>(services.at("Disposition:33554434")) == 45.,
                "Disposition did not follow the retained reference");
        }
    }

    void verifyActorStats(const Content::Config& config)
    {
        auto scripts = recordFixture();
        scripts->mSources.push_back({ ScriptKind::Server, "scripts/stats.v2.lua", R"(
            local services = Numidium.Services
            local actor = services.PlayerService:GetPlayers()[1].Actor
            local pages = assert(services.PersistenceService)
            local row = {Name = "Journal", Flags = {true, false}, Values = {1, 2.5}}
            pages:Set("World", nil, "test", "shared", row)
            pages:Set("Character", actor, "test", "page/0", row)
            pages:Set("CharacterWorld", actor, "test", "page/0", "local")
            pages:Set("Character", actor, "test", "discard", true)
            pages:Set("Character", actor, "test", "discard", nil)
            assert(not pages:Get("Character", actor, "test", "discard"))
            row.Values[2] = 0
            local copy = pages:Get("Character", actor, "test", "page/0")
            assert(pages:Decode(pages:Encode(copy)).Values[2] == 2.5)
            assert(not pcall(function() pages:Set("World", nil, "test", "bad", {1, key = 2}) end))
            local stats = actor.Morrowind.Stats
            local agility = stats.Attributes.Agility

            actor:SetAttribute("Agility", 45, true)
            assert(agility.Base == 40 and agility.Modified == 45)
            agility.Base = 50
            assert(agility.Base == 50 and agility.Modified == 55)
            assert(not pcall(function() agility.Modified = 0 end))

            local block = stats.Skills.Block
            assert(block:AddExperience(2.75))
            assert(block.Base == 4 and block.Progress == 0.75)
            assert(not block:AddExperience(-1))
            assert(not pcall(function() block.Base = 0/0 end))
            stats:SetReplicationScope(Numidium.Enum.ReplicationScope.ServerOnly)

            local merchant = services.WorldService:GetObjectById("988")
            local npc = merchant.Morrowind.Stats
            assert(npc.Skills.Block.Base == 25)
            npc.Skills.Block.Base = 37
            npc:SetReplicationScope(Numidium.Enum.ReplicationScope.Global)
        )" });
        auto world = fixture(config, false, scripts);
        WorldSave save{ "stat-tests", config };
        auto store = std::make_unique<WorldStore>(save, world);
        world.startObjects();
        restoreInventories(store->data(), world);
        const auto player = world.createCharacter(AccountId::generate(), "Customer");
        world.addPlayer(*player);
        SessionScripts server(world);
        auto& graph = server.world();
        const auto viewer = graph.find("player:" + std::to_string(player->mActor.mId));
        const auto actor = graph.find(viewer->mState.mActor);
        const auto hidden = graph.mReplication.project(actor->mState, viewer);
        require(!hidden.mMorrowind->mStats && !hidden.mAttributes.contains("Agility")
                && !hidden.mAttributes.contains("Block"),
            "Server-only stats reached their owner");
        const auto shared = graph.mReplication.project(graph.find("988")->mState, viewer);
        require(shared.mMorrowind->mStats && shared.mMorrowind->mStats->at("Block").mBase == 37,
            "Shared NPC skill missing");

        store->saveRoster(world, player->mAccount);
        store->saveChanges(world);
        store.reset();
        save.mConfig.mWorldId = world.identity().mId;
        auto restored = fixture(config, false, scripts);
        WorldStore reopened(save, restored);
        restored.startObjects();
        restoreInventories(reopened.data(), restored);
        const auto* returning = restored.selectCharacter(player->mAccount, player->mCharacter);
        require(returning != nullptr, "Lost character with stat overrides");
        restored.addPlayer(*returning, false);
        require(restoreCharacterInventory(reopened.data(), restored, *returning), "Missing player stats");
        auto& loaded = *restored.graph();
        const auto owner = loaded.playerFor(player->mCharacter.toString());
        const auto saved = loaded.find(owner->mState.mActor);
        require(saved->pages().mPortable.at("test/page/0") == loaded.mWorldPages.at("test/shared")
                && std::get<std::string>(saved->pages().mLocal.at("test/page/0").mData) == "local"
                && !saved->pages().mPortable.contains("test/discard"),
            "Structured pages lost their scope on restore");
        const auto npc = loaded.mReplication.project(loaded.find("988")->mState, owner);
        const auto character = loaded.mReplication.project(loaded.find(owner->mState.mActor)->mState, owner);
        require(npc.mMorrowind->mStats && npc.mMorrowind->mStats->at("Block").mBase == 37
                && !character.mMorrowind->mStats,
            "Lost NPC skill or stat audience after restart");
    }

    void verifyEquipmentCoverage(const Content::Config& config)
    {
        auto world = fixture(config);
        world.startObjects();
        const auto* player = world.createCharacter(AccountId::generate(), "Equipment");
        world.addPlayer(*player);
        auto& graph = *world.graph();
        const auto actor = "actor:" + std::to_string(player->mActor.mId);
        auto& inventory = world.inventory();
        inventory.resolve(graph.find("inventory:" + actor), 1);
        graph.mInventoryRule = [](const auto&, const InventoryRequest& request, const auto&, const auto&) {
            return World::InventoryDecision{ request.mAction };
        };
        graph.mEquipmentCoverage = [](const auto&, const std::string& slot) {
            if (slot == "Both")
                return std::set<std::string>{ "Both", "Left", "Right" };
            return std::set<std::string>{ slot };
        };
        const auto equip = [&](const std::string& slot) {
            const auto id = "stack:" + slot;
            if (!graph.find(id))
            {
                auto item = inventory.prototype("record:hat");
                item.mId = id;
                item.mParent = "inventory:" + actor;
                inventory.restore(std::move(item));
            }
            return inventory.execute(actor, { Action::Equip, id, {}, slot, 1 }, true);
        };
        require(equip("Left") && equip("Right"), "Independent equipment slots");
        graph.mEquipmentRequested = [](const auto& change) {
            return change.mSlot == "Right" ? World::EquipmentDecision::Deny : World::EquipmentDecision::Allow;
        };
        require(!equip("Both") && graph.equipped(actor, "Left") && graph.equipped(actor, "Right")
                && !graph.equipped(actor, "Both"), "Equipment veto partially changed the loadout");
        graph.mEquipmentRequested = {};
        require(equip("Both") && !graph.equipped(actor, "Left") && !graph.equipped(actor, "Right")
                && graph.equipped(actor, "Both"), "Multi-slot replacement did not commit atomically");
    }

    void verifyScriptInventory(const Content::Config& config)
    {
        auto scripts = recordFixture();
        auto world = fixture(config, false, scripts);
        world.startObjects();
        const auto player = world.createCharacter(AccountId::generate(), "Tester");
        world.addPlayer(*player);
        scripts->mSources.push_back({ ScriptKind::Server, "scripts/inventory.v2.lua", R"(
            local services = Numidium.Services
            local catalog = Numidium.Morrowind.Records
            local records = services.RecordService
            local base = records:GetRecord("HAT")
            assert(base.Name == "Hat" and base.Model == "hat.nif" and base.ClassName == "ArmorRecord")
            assert(base:IsA("ItemRecord") and base:IsA("WorldObjectRecord") and base:IsA("Object"))
            assert(not base:IsA("Item") and not base:IsA("NPCRecord") and not base.IsDynamic)
            assert(base == catalog.Armor:Get("hat") and base == catalog.Armor:GetAll()[1])
            assert(#catalog.Armor:GetAll() == 1 and not catalog.Armor:Get("deleted"))
            assert(not catalog.Weapons:Get("hat") and not records:GetRecord("ambiguous"))
            assert(catalog.Spells:Get("hat").Name == "Not an item")
            assert(catalog.Sounds:Get("ambiguous").Name == "Sound")
            assert(not pcall(function() base.Value = 5 end))
            assert(not pcall(function() base:SetAttribute("Value", 5) end))
            assert(not pcall(function() catalog.Armor:GetAll()[1] = nil end))
            assert(not pcall(function() records:CreateRecord("hAt", base, {}) end))
            local crate = catalog.Containers:CreateDraft(catalog.Containers:Get("crate"))
            crate.Capacity = 40
            assert(catalog.Containers:Create(crate).Capacity == 40)
            local runner = catalog.NPCs:CreateDraft(catalog.NPCs:Get("runner"))
            runner.Name = "Scout"
            assert(catalog.NPCs:Create(runner).Name == "Scout")
            local draft = catalog.Potions:CreateDraft()
            draft.Name = "Healing tonic"
            draft.Weight = 0.25
            draft.RecordId = "mod:tonic"
            draft.Effects:Add(catalog.MagicEffects:Get("heal"), {Duration = 8, Min = 5, Max = 2})
            assert(not pcall(function() catalog.Potions:Create(draft) end))
            draft.Effects[1].Max = 9
            local tonic = catalog.Potions:Create(draft)
            draft.Effects[1].Min = 1
            assert(tonic.Origin == "Runtime" and tonic.Effects[1].Min == 5 and tonic.Weight == 0.25)
            assert(tonic == catalog.Potions:Get("mod:tonic") and tonic:IsA("ItemRecord"))
            assert(not pcall(function() records:UpdateRecord(tonic, {Weight = 20}) end))
            assert(not pcall(function() tonic.Effects[1].Max = 0 end))
            local spell = catalog.Spells:CreateDraft(catalog.Spells:Get("heal"))
            spell.Name = "Restoration"
            assert(catalog.Spells:Create(spell).Effects[1].Duration == 5)
            local magic = catalog.Enchantments:CreateDraft()
            magic.Charge = 50
            magic.Effects:Add(catalog.MagicEffects:Get("light"), {Duration = 12})
            local armor = catalog.Armor:CreateDraft(base)
            armor.Enchantment = catalog.Enchantments:Create(magic)
            local enchanted = catalog.Armor:Create(armor)
            assert(enchanted.Enchantment == armor.Enchantment and enchanted.Enchantment.Charge == 50)
            local mortar = catalog.Apparatus:Get("MORTAR")
            assert(mortar.Quality == 2 and mortar.Type == Numidium.Morrowind.Enum.ApparatusType.MortarPestle)
            local service = services.InventoryService
            local time = services.TimeService

            time.OnTimePassageRequested:Connect(function(source)
                return source ~= "Training"
            end)

            local veto = time.OnRestRequested:Connect(function()
                return false
            end)

            veto:Disconnect()
            local actor = services.PlayerService:GetPlayers()[1].Actor
            local trader = services.WorldService:GetObjectById("987")
            assert(actor.CollisionHeight == 120 and actor.CollisionRadius == 16)
            assert(trader.CollisionHeight > 0 and trader.CollisionRadius > 0)
            assert(not pcall(function() actor.CollisionHeight = 200 end))
            assert(not pcall(function() trader.CollisionRadius = 1 end))

            local data = trader.Morrowind
            assert(trader:IsA("Actor") and data == trader.Morrowind and data.FactionId == "guild")
            assert(data.BaseDisposition == 50 and data.FactionRank == 2)
            assert(not pcall(function() data.BaseDisposition = 100 end))
            local crime = Numidium.Morrowind.Crime
            local chest = services.WorldService:GetObjectById("chest")
            local paper = services.WorldService:GetObjectById("paper:1")
            chest:SetAttribute("Faction", "guild")
            chest:SetAttribute("OwnerRank", 2)
            crime.SetFactionRank(actor, "Guild", 1)
            assert(crime.IsTheft(actor, paper, chest))
            crime.SetFactionRank(actor, "Guild", 2)
            assert(not crime.IsTheft(actor, paper, chest))
            assert(crime.GetStolenCount(actor, "paper") == 0 and not crime.IsExpelled(actor, "Guild"))
            assert(not time:PassTime("Training", 1))

            local bag = actor.Inventory
            assert(service.Execute and not service.Request and bag:IsA("Inventory"))
            local items, equipment = services.ItemService, services.EquipmentService
            items:RegisterProperty("Test.Quality", "Number")
            items:RegisterProperty("Test.Flag", "Boolean")
            assert(not pcall(function() items:RegisterProperty("Test.Quality", "Boolean") end))
            equipment:SetCoverageResolver(function(item, primary)
                return if primary == "Helmet" then {"Face"} else {}
            end)
            service.TransactionCommitted:Connect(function(event)
                local entry = event.Items[1]
                if event.Action == "Create" and entry.RecordId == "plant" then
                    assert(entry.Count == 3 and entry.SourceId == "" and entry.DestinationId == bag.Id)
                    assert(entry.ItemId == entry.Item.Id)
                    actor:SetAttribute("grant", true)
                elseif event.Action == "Split" then
                    assert(entry.SourceItemId ~= entry.ItemId and entry.SourceId == entry.DestinationId)
                    actor:SetAttribute("split", true)
                elseif event.Action == "Drop" then
                    actor:SetAttribute("failedDrop", true)
                end
            end)
            assert(actor.Equipment:IsA("Equipment") and actor.Equipment.Parent == actor)
            bag.ItemAdded:Connect(function(item)
                if item.IsValid then
                    actor:SetAttribute("added", true)
                end
            end)
            bag.ItemRemoved:Connect(function(item)
                actor:SetAttribute("removed", true)
            end)
            service:RegisterHandler(function(owner, action)
                assert(owner == actor)
                assert(not service:Execute(actor, "Create", "plant", 1))
                if action == "Drop" then
                    return false
                end
            end)
            assert(service:CreateItem(actor, "plant", 3, {["Test.Quality"] = 3.5}))
            local item = bag:GetItems()[1]
            assert(item.Parent == bag and item.Count == 3 and bag.TotalWeight == 3)
            local capacity = bag.Capacity

            actor:SetAttribute("Feather", 6)
            assert(actor.Encumbrance == 0 and bag.Capacity == capacity)
            actor:SetAttribute("Burden", 5)
            assert(actor.Encumbrance == 2 and bag.Capacity == capacity and bag.TotalWeight == 3)
            item:GetPropertyChangedSignal("Count"):Connect(function()
                actor:SetAttribute("count", item.Count)
            end)
            assert(not service:Execute(actor,"Drop",item))
            assert(service:Execute(actor,"Split",item,1))
            local other = bag:GetItems()[2]
            assert(items:GetProperty(other, "Test.Quality") == 3.5)
            assert(not pcall(function() items:SetProperty(item, "Test.Quality", false) end))
            assert(not pcall(function() item:SetAttribute("ItemProperty:Test.Flag", 42, true) end))
            items:SetProperty(other, "Test.Flag", true)
            assert(not service:Execute(actor, "Merge", other, 1, item))
            items:SetProperty(other, "Test.Flag", nil)
            assert(items:GetProperty(other, "Test.Flag") == nil)
            service.ItemConsumed:Connect(function(result)
                assert(result.Actor == actor and result.Record.RecordId == "plant")
                actor:SetAttribute("uses", (actor:GetAttribute("uses") or 0) + 1)
            end)
            assert(service:Execute(actor,"Use",other))
            assert(not other.IsValid)
            assert(service:Execute(actor, "Create", "hat"))
            local hat = bag:GetItems()[2]
            local attempts, changes = 0, 0
            local policy = false
            service.EquipmentRequested:Connect(function(event)
                assert(event.Actor == actor and event.Item == hat and event.Slot == "Helmet")
                assert(not service:Execute(actor, "Equip", hat, nil, nil, "Helmet"))
                attempts += 1
                return policy
            end)
            service.EquipmentChanged:Connect(function(event)
                assert(event.Actor == actor and event.Item == hat and event.ItemId == hat.Id)
                assert(event.Slot == "Helmet")
                assert((event.Action == "Equip") == (actor.Equipment:GetItem(event.Slot) == hat))
                changes += 1
            end)
            assert(not service:Execute(actor, "Use", hat, nil, nil, "CarriedRight"))
            assert(attempts == 0)
            assert(not service:Execute(actor, "Equip", hat, nil, nil, "Helmet"))
            policy = "Handled"
            assert(service:Execute(actor, "Use", hat, nil, nil, "Helmet"))
            assert(attempts == 2 and changes == 0 and not hat.EquippedSlot and hat.Count == 1)
            policy = true
            assert(service:Execute(actor, "Use", hat, nil, nil, "Helmet"))
            assert(equipment:GetOccupant(actor, "Face") == hat)
            assert(equipment:Unequip(actor, hat))
            assert(not equipment:GetOccupant(actor, "Face"))
            assert(equipment:Equip(actor, hat, "Helmet"))
            assert(attempts == 5 and changes == 3)
            assert(actor.Equipment:GetItem("Helmet") == hat)
            assert(actor.Equipment:GetRecord("Helmet") == hat.Record and hat.Record == base)
            local clone = records:CreateRecord("Test:hat", base, {Name = "Blue Hat", Weight = 2})
            assert(clone:IsA("ArmorRecord") and clone.IsDynamic and clone.Value == 10 and clone.Weight == 2)
            assert(clone == catalog.Armor:Get("test:hat") and #catalog.Armor:GetAll() == 3)
            assert(service:Execute(actor, "Create", clone.RecordId))
            local copy = bag:GetItems()[3]
            assert(copy.Record == clone and copy:IsA("Armor") and copy:IsA("WorldObject"))
            assert(not pcall(function() records:UpdateRecord(clone, {Weight = -1}) end))
            assert(not pcall(function() records:UpdateRecord(base, {Weight = 5}) end))
            assert(not pcall(function() records:UpdateRecord(clone, {Count = 3}) end))
            records:UpdateRecord(clone, {Value = 14, Name = "Green Hat", Weight = 1})
            assert(copy.Name == "Green Hat" and copy.Weight == 1 and clone.Revision == 2)
            assert(clone == copy.Record and clone.Value == 14 and base.Value == 10 and base.Weight == 4)
        )" });
        SessionScripts server(world, SessionMode::Private);
        require(server.world().mTimePassage("Travel") && !server.world().mTimePassage("Training")
                && server.world().mRestAction("Rest"),
            "Private time passage or disconnect policy failed");
        server.step(0.05);
        const auto actor = world.graph()->find("actor:" + std::to_string(player->mActor.mId));
        require(actor->mPrivate.contains("grant") && actor->mPrivate.contains("split")
                && !actor->mPrivate.contains("failedDrop"), "Committed inventory events");
        require(std::get<double>(actor->mPrivate.at("uses")) == 1, "Consumption event count");
        require(actor->mPrivate.contains("added") && actor->mPrivate.contains("removed")
                && std::get<double>(actor->mPrivate.at("count")) == 2,
            "Inventory event delivery");
    }

    void verifyConsole(const Content::Config& config, SessionMode mode)
    {
        auto bundle = recordFixture();
        bundle->mSources.push_back({ ScriptKind::Server, "scripts/console.v2.lua", R"(
            Numidium.Services.CommandService:RegisterCommand({
                Name = 'Who', Description = 'Return the authenticated player',
                Execute = function(context) return context.Actor.Id end,
            })
        )" });
        auto world = fixture(config, false, bundle);
        WorldSave save{ mode == SessionMode::Private ? "console" : "no-console", config };
        auto store = std::make_unique<WorldStore>(save, world);
        world.startObjects();
        restoreInventories(store->data(), world);
        const auto player = world.createCharacter(AccountId::generate(), "Tester");
        world.addPlayer(*player);
        SessionScripts scripts(world, mode);
        auto& graph = scripts.world();
        const auto owner = graph.find("player:" + std::to_string(player->mActor.mId));
        const auto actor = graph.find(owner->mState.mActor);
        auto& events = graph.mReplication.mOutgoing;
        graph.mUpdateRegions();
        require(!graph.find("989"), "Scenery was eagerly replicated");
        graph.deliver({ "Numidium.Command.Select", { std::string("989") }, owner->mState.mId });
        scripts.stepPaused(0.05);
        const auto wall = graph.find("989");
        require(bool(wall) == (mode == SessionMode::Private), "Wrong authority for scenery selection");
        const auto execute = [&](std::string command, bool success = true, bool complete = false,
                                 std::string target = "988") {
            events.clear();
            graph.deliver({ "Numidium.Command", { 1., command, complete, EventObject{ target } }, owner->mState.mId });
            scripts.stepPaused(0.05);
            const auto reply = std::ranges::find(events, "Numidium.Command", &RemoteMessage::mName);
            if (mode != SessionMode::Private)
            {
                require(reply == events.end(), "Multiplayer exposed a console endpoint");
                return std::string();
            }
            require(reply != events.end() && reply->mPlayer == owner->mState.mId, "No private console reply");
            const auto& args = reply->mArguments;
            const auto& text = std::get<std::string>(args.at(3));
            if (std::get<bool>(args.at(1)) != success)
                throw std::runtime_error(command + " unexpected result: " + text);
            return complete ? std::get<std::string>(args.at(2)) : text;
        };
        execute("player->SetAgility 125");
        const auto stats = graph.mReplication.project(actor->mState, owner).mMorrowind->mStats;
        require(stats && stats->at("Agility").mBase == (mode == SessionMode::Private ? 125 : 40),
            "Incorrect stat authority or replication");
        if (mode != SessionMode::Private)
            return;
        require(execute("Who") == actor->mState.mId, "Custom command did not receive the sender");
        require(wall->mState.mKind == Kind::Static && !graph.find("990"), "Selected the entire base record");
        const auto details = execute("ObjectInfo", true, false, "989");
        require(details.find("wall") != std::string::npos && details == execute("ori", true, false, "989"),
            "Missing static reference report");
        LuaV2::World replica(false);
        unsigned visibilityUpdates = 0;
        replica.mDisabledChanged = [&](const ObjectState&) { ++visibilityUpdates; };
        const auto replicateWall = [&] { replica.apply(graph.mReplication.project(wall->mState, owner), false); };
        replicateWall();
        execute("player->Disable", false);
        execute("Disable", true, false, "989");
        replicateWall();
        replicateWall();
        require(visibilityUpdates == 1 && replica.find("989")->mState.mAttributes.at("Disabled") == Value(true),
            "Disabled placement not replicated");
        execute("Enable", true, false, "989");
        replicateWall();
        require(visibilityUpdates == 2 && execute("GetDisabled", true, false, "989") == "0",
            "Cannot re-enable hidden reference");
        execute("Disable 989");
        execute("Enable 989");
        require(!wall->mState.mAttributes.contains("Disabled"), "Cannot restore a reference by ID");
        execute("Disable", true, false, "989");
        execute("SetBlock 88");
        require(execute("GetBlock") == "Block = 88", "Lost selected target");
        execute("player->SetHealth 500");
        require(execute("player->GetHealth") == "Health = 500", "Did not raise vital limit");
        execute("player->AddItem \"hat\", 3");
        execute("player->SetCondition hat 6");
        execute("player->RemoveItem hat 4", false);
        execute("player->RemoveItem hat 1");
        require(execute("player->GetItemCount hat") == "2", "Console stack edit failed");
        execute("player->AddItem hat -1", false);
        execute("player->SetBlock nan", false);
        execute("player->AddItem \"hat", false);
        execute("lua print(1)", false);
        execute("Set Timescale To 5");
        require(execute("player->setagil", true, true) == "player->SetAgility ", "Missing command completion");
        require(execute("AddItem hat", true, true) == "AddItem hat ", "Missing record completion");
        execute("AddSpell heal", false);
        execute("player->AddSpell heal");
        execute("player->RemoveSpell heal");
        execute("player->AddSoulGem rat misc_soulgem_azura");
        execute("Set GameHour To 12");
        require(execute("GetGameHour") == "GameHour = 12", "Clock edit failed");
        store->saveRoster(world, player->mAccount);
        store->saveChanges(world);
        store.reset();
        save.mConfig.mWorldId = world.identity().mId;
        auto restored = fixture(config, false, bundle);
        WorldStore reopened(save, restored);
        restored.startObjects();
        restoreInventories(reopened.data(), restored);
        const auto* returning = restored.selectCharacter(player->mAccount, player->mCharacter);
        require(returning != nullptr, "Missing console test character");
        restored.addPlayer(*returning, false);
        require(restoreCharacterInventory(reopened.data(), restored, *returning), "Missing edited inventory");
        auto& loaded = *restored.graph();
        require(loaded.find("989") && loaded.find("989")->mState.mAttributes.at("Disabled") == Value(true)
                && !loaded.find("990"), "Lost disabled scenery on restart");
        loaded.mUpdateRegions();
        require(loaded.mResolvePlacement("989") == loaded.find("989") && !loaded.mResolvePlacement("inventory:988"),
            "Could not resolve a hidden placement independently of the cursor");
        const auto viewer = loaded.playerFor(player->mCharacter.toString());
        const auto savedActor = loaded.find(viewer->mState.mActor);
        const auto sheet = loaded.mReplication.project(savedActor->mState, viewer).mMorrowind->mStats;
        require(sheet && sheet->at("Agility").mBase == 125
                && savedActor->mMechanics.at("VitalLimits").at("Health") == Value(500.),
            "Lost console stat changes on restart");
        require(std::ranges::any_of(loaded.objects(), [](const auto& entry) {
            const auto& stack = entry.second->mState.mStack;
            return stack && stack->mLegacy.mSoul == "rat";
        }), "Lost filled soul gem on restart");
    }

    void verifyLevelUp(const Content::Config& config)
    {
        auto world = fixture(config, false, recordFixture(), true,
            { { "Strength", 45 }, { "Intelligence", 50 }, { "Endurance", 40 }, { "Agility", 98 },
                { "Willpower", 100 }, { "Luck", 100 }, { "Speed", 100 }, { "Personality", 100 } });
        world.startObjects();
        auto& graph = *world.graph();
        graph.mGameSettings["ilevelup10mult"] = 5.;
        graph.mGameSettings["fleveluphealthendmult"] = 0.125;
        SessionScripts scripts(world, SessionMode::Private);
        const auto character = world.createCharacter(AccountId::generate(), "Sleeper");
        world.addPlayer(*character);
        const auto player = graph.find("player:" + std::to_string(character->mActor.mId));
        const auto actor = graph.find(player->mState.mActor);
        const auto& values = actor->mState.mAttributes;
        actor->mState.mGrounded = true;
        graph.setAttribute(actor, "RestEnabled", true, true);
        actor->mMechanics["MWClass"]["MajorBlock"] = true;
        auto& events = graph.mReplication.mOutgoing;
        const auto request = [&](RemoteMessage message) {
            events.clear();
            message.mPlayer = player->mState.mId;
            graph.deliver(message);
            scripts.stepPaused(0.25);
        };
        request({ "Numidium.Command", { 1., std::string("player->AddSkillExperience Block 12.5"), false } });
        const auto notice = std::ranges::find(events, "Numidium.SkillIncreased", &RemoteMessage::mName);
        require(notice != events.end() && notice->mPlayer == player->mState.mId
                && std::get<double>(notice->mArguments[1]) == 14 && std::get<bool>(notice->mArguments[2]),
            "Missing skill increase or level-ready notification");
        const RemoteMessage spend{ "Numidium.Rest",
            { std::string("LevelUp"), 1., std::string("Agility"), std::string("Endurance"), std::string("Strength") } };
        request(spend);
        require(values.at("Level") == Value(1.), "Advanced without rest");
        request({ "Numidium.Rest", { std::string("Open") } });
        require(std::ranges::find(events, "Numidium.Rest", &RemoteMessage::mName) != events.end(), "Rest did not open");
        request({ "Numidium.Rest", { std::string("Start"), 1., 1. } });
        request({ "Numidium.Rest", { std::string("Covered"), 1. } });
        scripts.stepPaused(0.25);
        require(std::ranges::any_of(events, [](const RemoteMessage& event) {
            return event.mName == "Numidium.Rest" && event.mArguments.size() == 8
                && std::get<bool>(event.mArguments[2]) && std::get<double>(event.mArguments[5]) == 12;
        }), "Rest did not offer level-up with specialization progress");
        const double health = std::get<double>(values.at("MaxHealth"));
        for (const auto& invalid : { "Agility", "Luck", "Fake" })
            request({ "Numidium.Rest", { std::string("LevelUp"), 1., std::string("Agility"),
                                           std::string("Strength"), std::string(invalid) } });
        request({ "Numidium.Rest", { std::string("LevelUp"), 1., std::string("Endurance") } });
        require(values.at("Level") == Value(1.)
                && graph.mReplication.project(actor->mState, player).mMorrowind->mStats->at("Agility").mBase == 98,
            "Invalid allocation modified stats");
        request(spend);
        request(spend);
        const auto sheet = graph.mReplication.project(actor->mState, player).mMorrowind->mStats;
        const auto& progress = actor->mMechanics.at("Progress");
        require(values.at("Level") == Value(2.) && values.at("MaxHealth") == Value(health + 41 * 0.125)
                && values.at("CanLevelUp") == Value(false) && sheet->at("Agility").mBase == 100
                && sheet->at("Strength").mBase == 46 && sheet->at("Endurance").mBase == 41
                && progress.at("LevelProgress") == Value(2.) && progress.at("Block") == Value(0.5)
                && progress.at("Specialization0") == Value(12.) && actor->mMechanics.at("SkillIncreases").empty(),
            "Level-up lost progress or misapplied attribute and health gains");
    }

    void verifyServiceTime(const Content::Config& config, SessionMode mode)
    {
        auto world = fixture(config, false, recordFixture(), true);
        WorldSave save{ mode == SessionMode::Private ? "private-lessons" : "shared-lessons", config };
        WorldStore store(save, world);
        world.startObjects();
        restoreInventories(store.data(), world);
        SessionScripts scripts(world, mode);
        auto& graph = scripts.world();
        const auto character = world.createCharacter(AccountId::generate(), "Student");
        world.addPlayer(*character);
        const auto id = character->mActor.mId;
        const auto player = graph.find("player:" + std::to_string(id));
        const auto actor = graph.find(player->mState.mActor);
        const auto trainer = graph.find("988");
        const auto& page = player->mState.mInteraction;
        const auto choose = [&](const std::string& name) {
            require(page.has_value(), "Trainer interaction closed early");
            const auto it = std::ranges::find(page->mOptions, name);
            require(it != page->mOptions.end(), "Missing trainer choice");
            const auto index = static_cast<std::uint8_t>(it - page->mOptions.begin() + 1);
            world.updateInteraction(id, InteractionChoice{ page->mRevision, index, {} });
        };
        const auto elapsed = [&]() {
            const auto& values = graph.find("simulation")->mState.mAttributes;
            return values.contains("Elapsed") ? std::get<double>(values.at("Elapsed")) : 0.;
        };
        const double hours = mode == SessionMode::Private ? 2. : 0.;
        const double start = elapsed();
        require(world.inventory().execute(actor->mState.mId, { Action::Create, "record:gold_001", {}, {}, 2000 }, true),
            "Could not fund lessons");
        actor->mMechanics["MWClass"]["MajorBlock"] = true;
        actor->mMechanics["Progress"]["Block"] = 0.75;
        graph.invalidateStats(actor);
        graph.setAttribute(actor, "Agility", 15., true);
        graph.setAttribute(graph.find(trainer->mState.mParent), "GridX", 0., true);
        bool travelled = false;
        graph.mHasCell = [](std::string_view) { return true; };
        graph.mTravel = [&](const auto&, const auto&) { return travelled = true; };
        require(world.activate(id, { 988, 0, 1 }, scripts.activation()) == ActivationDecision::Standard,
            "Failed to speak to trainer");
        choose("Train");
        require(page && page->mOptions == std::vector<std::string>{ "OK", "Alchemy", "Sneak", "Block" },
            "Training did not preserve tied skill order or top three");
        choose("Alchemy");
        require(page && page->mData.at("Refusal") == Value(std::string("sServiceTrainingWords")), "Trained beyond 100");
        choose("Sneak");
        require(page && page->mData.at("Refusal") == Value(std::string("sNotifyMessage17")), "Ignored modified attribute");
        graph.setAttribute(trainer, "Block", 2., true);
        choose("Block");
        require(page && page->mData.at("Refusal") == Value(std::string("sServiceTrainingWords"))
                && page->mData.at("Gold") == Value(2000.) && elapsed() == start,
            "Ignored trainer limit or charged for a refusal");
        graph.setAttribute(trainer, "Block", 25., true);
        choose("Block");
        require(!page && elapsed() == start + hours * 3600
                && actor->mMechanics.at("Progress").at("Block") == Value(0.75)
                && actor->mMechanics.at("Progress").at("LevelProgress") == Value(1.)
                && actor->mMechanics.at("SkillIncreases").at("Agility") == Value(1.)
                && graph.find("inventory:988")->mPrivate.at("GoldPool") == Value(70.),
            "Lesson time, gold or progression incorrect");
        require(world.activate(id, { 988, 0, 2 }, scripts.activation()) == ActivationDecision::Standard,
            "Could not reopen travel");
        choose("Travel");
        choose("Destination");
        require(travelled && !page && elapsed() == start + hours * 7200, "Travel time policy failed");
    }

    void verifyCommerce(const Content::Config& config)
    {
        const auto definitions = recordFixture();
        auto world = fixture(config, false, definitions);
        WorldSave save{ "service-tests", config };
        auto store = std::make_unique<WorldStore>(save, world);
        world.startObjects();
        restoreInventories(store->data(), world);
        SessionScripts scripts(world);
        auto& graph = scripts.world();
        auto& inventory = world.inventory();
        for (const auto source : { "Training", "Travel", "Jail", "Wait", "Rest", "Script" })
            require(!graph.mTimePassage(source), "Multiplayer accepted a time skip");
        require(!graph.mRestAction("Rest") && !graph.mRestAction("Wait"), "Multiplayer allowed rest or wait");
        const auto first = world.createCharacter(AccountId::generate(), "Customer")->mActor.mId;
        const auto second = world.createCharacter(AccountId::generate(), "Rival")->mActor.mId;
        const auto player = [&](ActorId id) { return graph.find("player:" + std::to_string(id)); };
        const auto choose = [&](ActorId id, std::size_t index, std::string input = {},
                                std::vector<std::string> fields = {}) {
            const auto& page = player(id)->mState.mInteraction;
            if (!page || index > page->mOptions.size())
                throw std::runtime_error(
                    "Missing option " + std::to_string(index) + " on " + (page ? page->mText : "closed interaction"));
            world.updateInteraction(id, InteractionChoice{ page->mRevision, static_cast<std::uint8_t>(index), input, std::move(fields) });
        };
        for (const auto id : { first, second })
        {
            world.addPlayer(world.players().at(id));
            require(inventory.execute(
                        "actor:" + std::to_string(id), { Action::Create, "record:gold_001", {}, {}, 45 }, true),
                "Create test payment");
            require(world.activate(id, { 988, 0, 1 }, scripts.activation()) == ActivationDecision::Standard,
                "Merchant activation failed");
            choose(id, 1);
            const auto& page = player(id)->mState.mInteraction;
            require(page && page->mItems.size() == 1, "Missing private merchant stock");
            const auto stack = page->mItems.begin()->first + " 1";
            choose(id, 2, page->mItems.begin()->first + " 2");
            require(page && page->mItems.begin()->second.mValue == 0, "Accepted an oversized purchase");
            choose(id, 2, stack);
            require(page && page->mItems.begin()->second.mValue == 1, "Purchase was not staged");
            choose(id, 3, stack);
            require(page && page->mItems.begin()->second.mValue == 0, "Purchase was not reversed");
            choose(id, 2, stack);
        }
        const auto firstBag = "inventory:actor:" + std::to_string(first);
        const auto secondBag = "inventory:actor:" + std::to_string(second);
        const auto goldCount = [&](const std::string& bag) {
            unsigned total = 0;
            for (const auto& [key, node] : graph.objects())
                if (node->mState.mParent == bag && node->mState.mRecord == "record:gold_001")
                    total += node->mState.mStack->mCount;
            return total;
        };
        require(goldCount(firstBag) == 45 && !findItem(graph, firstBag, "Hat"), "Preview changed inventory");
        choose(first, 4, "-46");
        require(player(first)->mState.mInteraction->mData.contains("Barter") && goldCount(firstBag) == 45,
            "Unaffordable offer lost the draft or spent gold");
        choose(first, 4, "-10");
        choose(second, 4, "-10");
        require(goldCount(firstBag) == 35 && goldCount(secondBag) == 45 && findItem(graph, firstBag, "Hat")
                && !findItem(graph, secondBag, "Hat"),
            "Failed to atomically settle competing offers");
        const auto reopen = [&](unsigned sequence) {
            choose(first, 0);
            require(world.activate(first, { 988, 0, sequence }, scripts.activation()) == ActivationDecision::Standard,
                "Merchant dialogue did not reopen");
        };
        // End the conversation to discard the temporary barter disposition before testing other prices.
        reopen(2);
        choose(first, 3);
        const auto& lesson = player(first)->mState.mInteraction;
        require(lesson && lesson->mData.at("ServiceList") == Value(std::string("Train"))
                && lesson->mOptions[1] == "Block" && lesson->mData.at("Price2") == Value(20.),
            "Incorrect training quote");
        choose(first, 2);
        require(!lesson && goldCount(firstBag) == 15 && graph.find(firstBag)->mPrivate.contains("Skill:Block"),
            "Training payment or skill gain failed");
        require(world.activate(first, { 988, 0, 3 }, scripts.activation()) == ActivationDecision::Standard,
            "Merchant dialogue did not reopen after training");
        choose(first, 3);
        choose(first, 2);
        require(lesson && lesson->mData.at("Price2") == Value(30.) && goldCount(firstBag) == 15
                && std::get<double>(graph.find(firstBag)->mPrivate.at("Skill:Block")) == 1,
            "Unpaid training changed state");
        choose(first, 1);
        choose(first, 1);
        choose(first, 3, findItem(graph, firstBag, "Hat")->mState.mId + " 1");
        choose(first, 4, "5");
        require(!findItem(graph, firstBag, "Hat") && goldCount(firstBag) == 20, "Merchant sale failed");
        reopen(4);
        choose(first, 4);
        const auto& shop = player(first)->mState.mInteraction;
        require(shop && shop->mOptions.size() == 2 && shop->mOptions[1] == "heal"
                && shop->mData.at("Price2") == Value(5.) && shop->mData.at("Gold") == Value(20.),
            "Incorrect spell shop quote");
        choose(first, 2);
        require(graph.find(firstBag)->mPrivate.contains("Spell:heal") && goldCount(firstBag) == 15
                && shop && shop->mOptions.size() == 1 && shop->mData.at("Purchased") == Value(true)
                && shop->mData.at("Gold") == Value(15.),
            "Spell purchase failed");
        choose(first, 1);
        choose(first, 4);
        require(graph.find("player:" + std::to_string(first))->mState.mInteraction->mOptions.size() == 1,
            "Offered a spell twice");
        choose(first, 1);
        choose(first, 5);
        const auto before = graph.mDynamicRecords.size();
        const std::string heal = "heal|0|1|1|9|0||";
        const std::string light = "light|2|4|6|5|1||";
        choose(first, 2, {}, { "Duplicate", "2", heal, heal });
        choose(first, 2, {}, { "Underpaid", "1", heal, light });
        choose(first, 2, {}, { "", "6", heal, light });
        for (const auto* invalid : { "light|1|4|6|5|1||", "unknown|2|4|6|5|1||", "light|2|6|4|5|1||",
                 "light|2|4|6|5|1|Sneak|", "light|2|4|6|5|1.5||", "light|2|4|6|5|51||" })
            choose(first, 2, {}, { "Invalid", "6", heal, invalid });
        require(graph.mDynamicRecords.size() == before && goldCount(firstBag) == 15,
            "Invalid spellmaking request changed records or gold");
        // Target multiplies the cumulative cost, including the preceding Self effect.
        choose(first, 2, {}, { "Healing Light", "6", heal, light });
        const auto count = graph.mDynamicRecords.size();
        const auto buyer = player(first)->mState.mActor;
        CraftRequest unaffordable{ "Spellmaking", graph.find(buyer), graph.find("988"), {}, {}, {}, false,
            graph.find(firstBag)->mState.mRevision, 1000, 0 };
        unaffordable.mProduct = RecordDraft{ "Spells", {}, { { "Name", std::string("Unaffordable") } },
            { { { "EffectId", std::string("heal") } } } };
        require(!inventory.craft(unaffordable) && graph.mDynamicRecords.size() == count && goldCount(firstBag) == 9,
            "Unpaid spellmaking published a record or spent gold");
        const auto spells = inventory.spellbook(graph.find(firstBag));
        const auto made = std::ranges::find_if(spells, [](const auto& id) { return id.starts_with("runtime:"); });
        require(made != spells.end() && inventory.catalog().mMagic.at("spell:" + *made).mEffects.size() == 2
                && inventory.catalog().mMagic.at("spell:" + *made).mCost == 6
                && inventory.catalog().mSpells.at(*made).mName == "Healing Light"
                && goldCount(firstBag) == 9, "Spellmaking did not commit its effects and price");
        const auto& effects = inventory.catalog().mMagic.at("spell:" + *made).mEffects;
        require(effects[0].mDuration == 9 && effects[1].mRange == 2 && effects[1].mArea == 1
                && effects[1].mMin == 4 && effects[1].mMax == 6,
            "Spellmaking changed customized effect parameters");
        choose(first, player(first)->mState.mInteraction->mOptions.size());
        choose(first, 5);
        require(!graph.find(firstBag)->mPrivate.contains("Disposition:988") && goldCount(firstBag) == 9,
            "Unpaid bribe changed disposition");
        choose(first, player(first)->mState.mInteraction->mOptions.size());
        choose(first, 2);
        require(graph.find(firstBag)->mPrivate.contains("Disposition:988")
                && !graph.find(secondBag)->mPrivate.contains("Disposition:988"),
            "NPC relations leaked across players");
        choose(first, 0);

        const auto actor = "actor:" + std::to_string(first);
        const auto create = [&](const std::string& item) {
            require(inventory.execute(actor, { Action::Create, "record:" + item }, true), "Missing crafting material");
        };
        const auto use = [&](const std::string& name) {
            auto item = findItem(graph, firstBag, name);
            require(item
                    && inventory.execute(actor,
                        { .mAction = Action::Use, .mTarget = item->mState.mId, .mRevision = item->mState.mRevision },
                        false),
                "Could not use crafting tool");
        };
        create("mortar");
        create("retort");
        const auto mortar = findItem(graph, firstBag, "Mortar");
        const auto retort = findItem(graph, firstBag, "Retort");
        for (const auto* material : { "plant", "leaf" })
            require(inventory.execute(actor, { Action::Create, std::string("record:") + material, {}, {}, 3 }, true),
                "Missing ingredients");
        use("Retort");
        const auto plant = findItem(graph, firstBag, "Plant");
        const auto leaf = findItem(graph, firstBag, "Leaf");
        std::vector<std::string> recipe{ "Potion", "1", mortar->mState.mId, "", "", retort->mState.mId,
            plant->mState.mId, plant->mState.mId };
        choose(first, 2, {}, recipe);
        require(plant->mState.mStack->mCount == 3, "Duplicate recipe consumed ingredients");
        recipe.back() = leaf->mState.mId;
        recipe[2].clear();
        choose(first, 2, {}, recipe);
        require(leaf->mState.mStack->mCount == 3, "Brewing worked without a mortar");
        recipe[2] = mortar->mState.mId;
        choose(first, 2, {}, recipe);
        const auto potion = findItem(graph, firstBag, "Potion");
        require(potion && potion->mState.mStack->mCount == 1 && leaf->mState.mStack->mCount == 2,
            "Brewing did not exchange both ingredients");
        recipe[1] = "99";
        choose(first, 2, {}, recipe);
        require(!findItem(graph, firstBag, "Leaf") && !findItem(graph, firstBag, "Plant")
                && potion->mState.mStack->mCount == 3 && inventory.catalog().mMagic.contains(potion->mState.mRecord),
            "Batch brewing did not clamp to remaining stacks and reuse the generated potion");
        choose(first, 1);

        for (const auto* material : { "plant", "leaf", "root", "bud" })
            require(inventory.execute(actor, { Action::Create, std::string("record:") + material, {}, {}, 2 }, true),
                "Missing four-ingredient recipe materials");
        use("Mortar");
        const auto root = findItem(graph, firstBag, "Root");
        const auto herb = findItem(graph, firstBag, "Plant");
        std::vector<std::string> mixture{ "Mixture", "2", mortar->mState.mId, "", "", "",
            root->mState.mId, herb->mState.mId };
        choose(first, 2, {}, mixture);
        require(root->mState.mStack->mCount == 1 && herb->mState.mStack->mCount == 1
                && !findItem(graph, firstBag, "Mixture")
                && player(first)->mState.mInteraction->mData.at("Made") == Value(0.),
            "Incompatible ingredients should consume just one set and yield no potion");
        mixture.push_back(findItem(graph, firstBag, "Leaf")->mState.mId);
        mixture.push_back(findItem(graph, firstBag, "Bud")->mState.mId);
        choose(first, 2, {}, mixture);
        const auto mixed = findItem(graph, firstBag, "Mixture");
        require(mixed && mixed->mState.mStack->mCount == 1 && !root->mValid && !herb->mValid,
            "Four-ingredient brewing did not consume the correct stacks");
        const auto& mix = inventory.catalog().mMagic.at(mixed->mState.mRecord).mEffects;
        require(mix.size() == 2 && mix.front().mId == "light" && mix.back().mId == "heal"
                && mix.back().mMin + 1 == inventory.catalog().mMagic.at(potion->mState.mRecord).mEffects.front().mMin,
            "Pair order or optional retort bonus was lost");
        choose(first, 1);

        require(inventory.execute(actor, { Action::Create, "record:hammer", {}, {}, 2 }, true),
            "Could not create a stack of tools");
        create("hat");
        const auto hat = findItem(graph, firstBag, "Hat");
        hat->mState.mStack->mLegacy.mCondition = 75;
        use("Hammer");
        const auto hammer = findItem(graph, firstBag, "Hammer");
        require(shop && shop->mTarget == firstBag && shop->mData.at("Tool") == Value(hammer->mState.mId),
            "Using a hammer did not open inventory repair");
        choose(first, 2, {}, { hammer->mState.mId });
        require(hammer->mState.mStack->mLegacy.mCondition == 2, "Invalid repair spent a tool use");
        choose(first, 2, {}, { hat->mState.mId });
        require(hat->mState.mStack->mLegacy.mCondition > 75 && hat->mState.mStack->mLegacy.mCondition <= 100
                && hammer->mState.mStack->mLegacy.mCondition == 1 && shop->mData.at("Result") == Value(std::string("Success")),
            "Player repair failed");
        hat->mState.mStack->mLegacy.mCondition = 99;
        choose(first, 2, {}, { hat->mState.mId });
        const auto spare = findItem(graph, firstBag, "Hammer");
        require(hat->mState.mStack->mLegacy.mCondition == 100 && !hammer->mValid && shop && spare
                && spare->mState.mStack->mLegacy.mCondition == 2 && shop->mData.contains("Broken")
                && shop->mData.at("Tool") == Value(spare->mState.mId), "Failed to select the unused spare hammer");
        choose(first, 1);

        hat->mState.mStack->mLegacy.mCondition = 99;
        const CraftRequest miss{ .mAction = "Condition", .mActor = graph.find(actor), .mTool = spare, .mFirst = hat,
            .mRevision = graph.find(firstBag)->mState.mRevision, .mAmount = 0 };
        require(inventory.craft(miss) && !inventory.craft(miss) && spare->mState.mStack->mLegacy.mCondition == 1
                && hat->mState.mStack->mLegacy.mCondition == 99, "A failed attempt must spend exactly one use");
        use("Hammer");
        choose(first, 2, {}, { hat->mState.mId });
        require(!spare->mValid && shop && shop->mData.contains("Broken") && shop->mData.at("Tool") == Value(std::string{}),
            "Exhausting the last hammer should leave the tool picker available");
        choose(first, 1);

        hat->mState.mStack->mLegacy.mCondition = 99;
        hat->mState.mStack->mSlot = "Helmet";
        require(world.activate(first, { 988, 0, 5 }, scripts.activation()) == ActivationDecision::Standard,
            "Could not visit repair merchant");
        choose(first, 2);
        require(shop && shop->mOptions.size() == 2 && shop->mOptions[1] == hat->mState.mId
                && shop->mData.at("Price2") == Value(1.), "Incorrect merchant repair quote");
        ++hat->mState.mRevision;
        choose(first, 2);
        require(hat->mState.mStack->mLegacy.mCondition == 99 && goldCount(firstBag) == 9, "Accepted stale repair quote");
        choose(first, 2);
        require(shop && shop->mOptions.size() == 1 && hat->mState.mStack->mLegacy.mCondition == 100
                && hat->mState.mStack->mSlot == "Helmet" && goldCount(firstBag) == 8,
            "Merchant repair changed equipment or charged incorrectly");
        hat->mState.mStack->mSlot.clear();
        choose(first, 1);
        choose(first, 0);

        create("gem");
        const auto spent = findItem(graph, firstBag, "Gem");
        const auto oldCount = graph.mDynamicRecords.size();
        const CraftRequest failedEnchant{ .mAction = "Transform", .mActor = graph.find(actor),
            .mTool = spent, .mFirst = hat, .mRevision = graph.find(firstBag)->mState.mRevision, .mAmount = 1,
            .mFailed = true };
        require(inventory.craft(failedEnchant) && !inventory.craft(failedEnchant) && !spent->mValid
                && graph.mDynamicRecords.size() == oldCount && hat->mState.mRecord == "record:hat",
            "Failed enchantment must only spend the gem once");
        create("gem");
        use("Gem");
        require(shop && shop->mData.contains("SoulChoice"), "Missing filled gem choice");
        choose(first, 2);
        const auto gem = findItem(graph, firstBag, "Gem");
        require(shop && shop->mData.contains("Enchanting"), "Missing enchanting editor");
        choose(first, 2, {}, { "Invalid", "0", hat->mState.mId, gem->mState.mId, "3", heal });
        choose(first, 2, {}, { "Invalid", "0", hat->mState.mId, gem->mState.mId, "2", "heal|1|1|1|9|0||" });
        require(gem->mValid && hat->mState.mRecord == "record:hat", "Accepted illegal style or range");
        choose(first, 2, {}, { "Healing Hat", "0", hat->mState.mId, gem->mState.mId, "2", heal });
        const auto enchanted = hat->mState.mRecord;
        require(enchanted != "record:hat" && inventory.catalog().mEnchantments.contains(enchanted)
                && hat->mState.mName == "Healing Hat" && hat->mState.mStack->mLegacy.mCharge == 10
                && !findItem(graph, firstBag, "Gem"), "Enchant failed");
        hat->mState.mStack->mLegacy.mCharge = 1;
        create("gem");
        use("Gem");
        choose(first, 1);
        require(shop && shop->mData.contains("Recharge"), "Missing recharge window");
        choose(first, 2, {}, { hat->mState.mId });
        require(hat->mState.mStack->mLegacy.mCharge >= 1 && hat->mState.mStack->mLegacy.mCharge <= 10
                && !findItem(graph, firstBag, "Gem") && shop && shop->mData.contains("Result"), "Recharge failed");
        choose(first, 1);

        require(world.activate(first, { 988, 0, 6 }, scripts.activation()) == ActivationDecision::Standard,
            "Potion maker could not visit merchant");
        create("misc_soulgem_azura");
        create("hat");
        const auto star = findItem(graph, firstBag, "Star");
        const auto secondHat = findItem(graph, firstBag, "Hat");
        choose(first, 6);
        require(shop && shop->mData.contains("Enchanting") && shop->mData.at("SelfEnchant") == Value(false),
            "Missing merchant enchanting service");
        const auto balance = goldCount(firstBag);
        choose(first, 2, {}, { "Unpaid", "0", secondHat->mState.mId, star->mState.mId, "2", heal });
        require(shop && star->mState.mStack->mLegacy.mSoul == "rat" && secondHat->mState.mRecord == "record:hat"
                && goldCount(firstBag) == balance, "Merchant accepted a forged price");
        choose(first, 2, {}, { "Commission", "1", secondHat->mState.mId, star->mState.mId, "2", heal });
        require(shop && !shop->mData.contains("Enchanting") && star->mValid && star->mState.mStack->mLegacy.mSoul.empty()
                && secondHat->mState.mName == "Commission" && goldCount(firstBag) == balance - 1
                && inventory.catalog().mEnchantments.at(secondHat->mState.mRecord)
                    == inventory.catalog().mEnchantments.at(enchanted),
            "Merchant payment, reusable soul gem or linked enchantment reuse failed");
        choose(first, 1);
        choose(first, 3, potion->mState.mId + " 1");
        choose(first, 4, "1");
        require(potion->mState.mStack->mCount == 2, "Merchant refused a player-made potion");
        if (player(first)->mState.mInteraction)
            choose(first, 0);
        if (player(second)->mState.mInteraction)
            choose(second, 0);
        require(world.activate(second, { 988, 0, 2 }, scripts.activation()) == ActivationDecision::Standard,
            "Second player could not visit the merchant");
        choose(second, 1);
        const auto& stock = player(second)->mState.mInteraction;
        require(stock && std::ranges::any_of(stock->mItems, [&](const auto& entry) {
            return graph.find(entry.first)->mState.mRecord == potion->mState.mRecord;
        }), "Sold potion missing from second player's merchant stock");
        choose(second, 1);
        choose(second, 0);

        auto loot = inventory.prototype("record:plant");
        loot.mId = "guild-plant";
        loot.mParent = "cell:" + config.mCell;
        loot.mStack->mLegacy.mFaction = "guild";
        inventory.place(std::move(loot));
        require(inventory.execute(actor, { Action::Pickup, "guild-plant" }, false), "Failed faction pickup");

        RecordDraft orphan{ "Potions", {}, { { "Name", std::string("Orphan") } },
            { { { "EffectId", std::string("heal") } } } };
        const auto unused = inventory.publishRecord(inventory.prepareRecord(orphan, true));
        require(unused == inventory.publishRecord(inventory.prepareRecord(orphan, true)),
            "Duplicate generated definition was not reused");

        const auto keepsake = inventory.createRecord(
            "custom:hat", *definitions->mRecords->find("hat"), { { "Name", std::string("Keepsake") } });
        require(inventory.execute(actor, { Action::Create, keepsake->mState.mId }, true), "Create runtime item");
        inventory.updateRecord(keepsake, { { "Weight", 2. } });
        store->saveRoster(world, world.players().at(first).mAccount);
        store->saveRoster(world, world.players().at(second).mAccount);
        store->saveChanges(world);
        store.reset();
        auto restored = fixture(config, false, definitions);
        save.mConfig.mWorldId = world.identity().mId;
        WorldStore reopened(save, restored);
        restored.startObjects();
        restoreInventories(reopened.data(), restored);
        const auto& original = world.players().at(first);
        const auto* returning = restored.selectCharacter(original.mAccount, original.mCharacter);
        require(returning && returning->mActor.mId == first, "Missing character after restart");
        restored.addPlayer(*returning, false);
        require(restoreCharacterInventory(reopened.data(), restored, *returning), "Missing character save");
        require(restored.graph()->find(actor)->mMechanics.at("Stolen/plant").at("Faction:guild") == Value(1.),
            "Missing character theft history on restore");
        require(!restored.graph()->find(unused->mState.mId), "Unreferenced generated record survived collection");
        const auto savedItem = findItem(*restored.graph(), firstBag, "Keepsake");
        const auto savedRecord = restored.graph()->record("record:custom:hat", "Armor");
        require(savedRecord && savedRecord->mState.mRevision == 2 && savedItem
                && savedItem->mState.mRecord == savedRecord->mState.mId && savedItem->mState.mStack->mWeight == 2,
            "Lost runtime record, revision or dependent stack on restore");
        const auto& profile = restored.graph()->find(firstBag)->mPrivate;
        const auto savedStar = findItem(*restored.graph(), firstBag, "Star");
        require(findItem(*restored.graph(), firstBag, "Commission")
                && findItem(*restored.graph(), firstBag, "Healing Hat")
                && savedStar && savedStar->mState.mStack && savedStar->mState.mStack->mLegacy.mSoul.empty(),
            "Lost commissioned item or refilled reusable gem during restore");
        require(profile.contains("Spell:heal") && profile.contains("Spell:" + *made)
                && restored.inventory().catalog().mMagic.at("spell:" + *made).mEffects.size() == 2
                && restored.inventory().catalog().mEnchantments.contains(enchanted)
                && restored.inventory().catalog().mMagic.contains("enchantment:" + restored.inventory().catalog().mEnchantments.at(enchanted))
                && findItem(*restored.graph(), firstBag, "Potion")
                && findItem(*restored.graph(), firstBag, "Potion")->mState.mStack->mCount == 2
                && restored.inventory().catalog().mMagic.at(potion->mState.mRecord).mEffects.size() == 1,
            "Lost crafted items or spells on restore");
    }

    void verifyInventoryAccess(const Content::Config& config)
    {
        auto world = fixture(config);
        world.startObjects();
        SessionScripts scripts(world);
        auto& graph = scripts.world();
        auto& inventory = world.inventory();
        const auto player = world.createCharacter(AccountId::generate(), "Prisoner");
        world.addPlayer(*player);
        const auto actor = "actor:" + std::to_string(player->mActor.mId);
        const auto bag = "inventory:" + actor;
        const auto owner = graph.find(actor);
        const auto run = [&](InventoryRequest request) { return inventory.execute(actor, request, false); };
        const InventoryRequest pickup{ Action::Pickup, "paper:0" };
        const auto directPickup = [&] {
            InventoryRequest request{ Action::Pickup, "paper:0", bag };
            request.mDestinationRevision = graph.find(bag)->mState.mRevision;
            return run(request);
        };
        const InventoryRequest open{ Action::Open, "chest" };

        require(run(open), "A missing inventory flag must allow normal play");
        const auto hat = findItem(graph, "inventory:chest", "Hat");
        graph.setAttribute(owner, "InventoryMenuEnabled", false, true);
        require(!run(pickup) && !directPickup() && !run(open), "Disabled inventory allowed pickup or container access");
        require(!run({ Action::Transfer, hat->mState.mId, bag }) && !run({ Action::TakeAll, "inventory:chest" }),
            "Disabled inventory allowed looting an already open container");
        inventory.checkAccess();
        require(!inventory.canSee(actor, hat->mState), "Disabled inventory kept a container open");

        require(inventory.execute(actor, { Action::Create, "record:hat" }, true), "Blocked a scripted grant");
        const auto gift = findItem(graph, bag, "Hat");
        require(gift && !run({ Action::Equip, gift->mState.mId, {}, "Helmet" })
                && !run({ Action::Use, gift->mState.mId, {}, "Helmet" }),
            "Disabled inventory allowed equipment changes");
        require(inventory.execute(actor, { Action::Destroy, gift->mState.mId }, true), "Blocked scripted removal");

        graph.setAttribute(owner, "InventoryMenuEnabled", true, true);
        graph.setAttribute(owner, "KnockedDown", true, true);
        require(!directPickup(), "Knocked down actor picked up a world item");
        graph.setAttribute(owner, "KnockedDown", false, true);
        require(run(pickup) && run(open), "Inventory actions did not resume after unlock");
    }

    void verifySneaking(const Content::Config& config)
    {
        auto world = fixture(config, true);
        world.startObjects();
        auto& graph = *world.graph();
        graph.mGameSettings["fsneakusedelay"] = 0.1;
        graph.mGameSettings["fsneakusedist"] = 200.;
        graph.mGameSettings["fsneakskillmult"] = 20.;
        graph.mGameSettings["fsneakviewmult"] = 0.;
        graph.mGameSettings["fsneaknoviewmult"] = 0.;
        SessionScripts scripts(world);
        const auto join = [&](const char* name) {
            const auto id = world.createCharacter(AccountId::generate(), name)->mActor.mId;
            world.addPlayer(world.players().at(id));
            return graph.find("player:" + std::to_string(id));
        };
        const auto owner = join("Sneaker");
        const auto other = join("Bystander");
        const auto actor = graph.find(owner->mState.mActor);
        const auto guard = graph.find("987");
        graph.mActiveCells.insert(actor->mState.mParent);
        graph.setAttribute(actor, "Sneaking", true, true);
        graph.setAttribute(actor, "Agility", 0., true);
        graph.setAttribute(actor, "Luck", 0., true);
        bool sight = false;
        world.inventory().mCellLineOfSight = [&](const ObjectState& observer, Point, Point, std::uint32_t) {
            return observer.mId == actor->mState.mId || (sight && observer.mId == guard->mState.mId);
        };
        const auto advance = [&] {
            for (int i = 0; i < 4; ++i)
                scripts.step(0.05);
        };
        const auto experience = [&] {
            const auto it = actor->mMechanics.find("Progress");
            return it == actor->mMechanics.end() || !it->second.contains("Sneak")
                ? 0. : std::get<double>(it->second.at("Sneak"));
        };
        const auto hidden = [&] {
            const auto& attrs = actor->mState.mAttributes;
            return attrs.contains("SneakUndetected") && attrs.at("SneakUndetected") == Value(true);
        };

        advance();
        require(hidden() && experience() == 0, "Sneaking without an observer earned experience");
        require(graph.mReplication.project(actor->mState, owner).mAttributes.contains("SneakUndetected")
                && !graph.mReplication.project(actor->mState, other).mAttributes.contains("SneakUndetected"),
            "Sneak detection feedback was not private to the player");

        sight = true;
        guard->mState.mPosition.mX = actor->mState.mPosition.mX + 300;
        advance();
        require(experience() == 0, "A distant observer trained Sneak");
        guard->mState.mPosition = actor->mState.mPosition;
        graph.setAttribute(guard, "Companion", true, true);
        advance();
        require(experience() == 0, "Companion trained Sneak");
        graph.setAttribute(guard, "Companion", false, true);
        advance();
        require(hidden() && experience() > 0, "Avoiding a nearby guard did not train Sneak");

        // The same roll must respond to a change of skill without waiting five seconds.
        graph.setAttribute(actor, "Sneak", 0., true);
        const double progress = experience();
        advance();
        require(!hidden() && experience() == progress, "Detection did not interrupt Sneak progress");

        // At exactly even odds the result must stay consistent until the roll expires.
        graph.setAttribute(actor, "Chameleon", 50., true);
        advance();
        const bool concealed = hidden();
        for (int i = 0; i < 10; ++i)
        {
            advance();
            require(hidden() == concealed, "Awareness rerolled during a five-second interval");
        }

        auto loot = world.inventory().prototype("record:hat");
        loot.mId = "guarded";
        loot.mParent = actor->mState.mParent;
        loot.mStack->mLegacy.mOwner = "merchant";
        world.inventory().place(std::move(loot));
        require(world.inventory().execute(actor->mState.mId, { Action::Pickup, "guarded", {}, {}, 1 }, false),
            "Sneak test pickup failed");
        require((actor->mState.mAttributes.at("Bounty") == Value(0.)) == concealed,
            "Theft disagreed with the observer's current awareness roll");
        graph.setAttribute(actor, "Sneaking", false, true);
        scripts.step(0.05);
        require(!actor->mState.mAttributes.contains("SneakUndetected"), "Sneak feedback outlived the stance");
    }

    void verifyTheft(const Content::Config& config)
    {
        auto world = fixture(config, true);
        world.startObjects();
        auto& graph = *world.graph();
        graph.mGameSettings["fcrimestealing"] = 0.5;
        SessionScripts scripts(world);
        const auto id = world.createCharacter(AccountId::generate(), "Customer")->mActor.mId;
        world.addPlayer(world.players().at(id));
        const auto actor = graph.find("actor:" + std::to_string(id));
        const auto player = graph.find("player:" + std::to_string(id));
        const auto bag = "inventory:" + actor->mState.mId;
        const auto cell = actor->mState.mParent;
        graph.mActiveCells.insert(cell);
        scripts.step(0.05);
        auto& inventory = world.inventory();
        const auto take = [&](std::string key, std::string owner, bool direct = false) {
            auto loot = inventory.prototype("record:hat");
            loot.mId = key;
            loot.mParent = cell;
            loot.mStack->mLegacy.mOwner = owner;
            inventory.place(std::move(loot));
            InventoryRequest request{ Action::Pickup, key };
            if (direct)
            {
                request.mDestination = bag;
                request.mDestinationRevision = graph.find(bag)->mState.mRevision;
                request.mFocus.mHit = graph.find(key)->mState.mPosition;
            }
            require(inventory.execute(actor->mState.mId, request, false), "Owned world pickup rejected");
            require(graph.find(key)->mState.mParent == bag, "Pickup lost the identity of the carried stack");
        };
        const auto bounty = [&] {
            const auto& stats = actor->mState.mAttributes;
            return stats.contains("Bounty") ? std::get<double>(stats.at("Bounty")) : 0.;
        };
        const auto& ledger = actor->mMechanics;
        take("mine", "player");
        require(!ledger.contains("Stolen/hat"), "Personal property counted as stolen");
        graph.setAttribute(actor, "Chameleon", 10000., false);
        take("unseen", "merchant");
        require(bounty() == 0 && ledger.at("Stolen/hat").at("Owner:merchant") == Value(1.),
            "Unseen theft should be tracked without reporting it");
        graph.setAttribute(actor, "Chameleon", 0., false);

        // Only the tall guard can see over the counter. Check both endpoints independently.
        const auto guard = graph.find("987");
        guard->mState.mBounds = { 24, 160 };
        bool checkedSight = false;
        inventory.mCellLineOfSight = [&](const ObjectState& observer, Point from, Point to, std::uint32_t) {
            if (observer.mId == actor->mState.mId)
                return true; // Pickup reach is checked separately.
            if (observer.mId != guard->mState.mId)
                return false;
            checkedSight = from.mZ == observer.mPosition.mZ + 152 && to.mZ == actor->mState.mPosition.mZ + 114;
            return checkedSight;
        };
        take("seen", "merchant", true);
        inventory.mCellLineOfSight = {};
        require(checkedSight && bounty() == 5 && ledger.at("Stolen/hat").at("Owner:merchant") == Value(2.),
            "Guard failed to report the witnessed theft");
        require(inventory.execute(actor->mState.mId, { Action::Create, "record:gold_001", {}, {}, 9 }, true),
            "Missing test payment");
        scripts.step(0.05);
        world.updateInteraction(id, {});
        const auto& page = player->mState.mInteraction;
        require(page && page->mOptions.size() == 3, "Guard did not confront the player");
        graph.mMarkerContainer = [&](const auto&, auto, auto, auto&) { return graph.find("evidence"); };
        world.updateInteraction(id, InteractionChoice{ page->mRevision, 1 });
        require(!page && bounty() == 0 && !ledger.contains("Stolen/hat") && graph.totalWeight(bag) == 4
                && graph.totalWeight("inventory:evidence") == 8 && findItem(graph, bag, "Gold")->mState.mStack->mCount == 4,
            "Paying the fine did not confiscate exactly the stolen goods");

        graph.setAttribute(actor, "Chameleon", 10000., false);
        take("resale", "merchant");
        graph.setAttribute(actor, "Chameleon", 0., false);
        const auto merchant = graph.find("988");
        const auto choose = [&](InteractionInput choice) { return graph.mInteract(actor, merchant, choice); };
        require(choose(-1) && choose(1) && choose({ 3, "resale 1" }), "Missing merchant sell offer");
        const auto refused = choose({ 4, "0" });
        require(refused && refused->mText == "That belongs to me!" && !ledger.contains("Stolen/hat")
                && graph.totalWeight(bag) == 4 && bounty() == 5 && findItem(graph, bag, "Gold")->mState.mStack->mCount == 4,
            "Merchant paid for stolen merchandise or failed to report theft");
        scripts.step(0.05);
        world.updateInteraction(id, {});
        require(page && page->mOptions.size() == 2 && page->mOptions.front() == "Go to jail",
            "Guard offered payment without enough gold");
        world.updateInteraction(id, InteractionChoice{ page->mRevision, 2 });
        require(!page && bounty() == 5 && actor->mState.mAttributes.at("InCombat") == Value(true),
            "Resisting arrest did not start combat");
    }

    void verifyTransactions(const Content::Config& config)
    {
        auto world = fixture(config);
        world.startObjects();
        SessionScripts scripts(world);
        auto& graph = scripts.world();
        auto& inventory = world.inventory();
        const auto player = world.createCharacter(AccountId::generate(), "First");
        world.addPlayer(*player);
        const auto actor = "actor:" + std::to_string(player->mActor.mId);
        const auto bag = "inventory:" + actor;
        const auto user = graph.find("player:" + std::to_string(player->mActor.mId));
        const auto trader = graph.find("987");
        const auto talk = [&] { return world.activate(player->mActor.mId, { 987, 0, 1 }, scripts.activation()); };
        graph.setAttribute(trader, "Dead", true, true);
        require(talk() == ActivationDecision::Reject, "Started dialogue with dead trader");
        graph.setAttribute(trader, "Dead", false, true);
        require(talk() == ActivationDecision::Standard && user->mState.mInteraction, "Failed to start dialogue");
        graph.setAttribute(trader, "InCombat", true, false);
        world.updateInteraction(player->mActor.mId, {});
        require(!user->mState.mInteraction, "Combat failed to interrupt dialogue");
        const auto chest = graph.find("chest");
        const auto contents = graph.find("inventory:chest");
        const auto run = [&](InventoryRequest request) { return inventory.execute(actor, request, false); };
        const InventoryRequest open{ Action::Open, "chest" };

        const auto npc = graph.put({ .mId = "npc", .mKind = Kind::NPC, .mParent = chest->mState.mParent });
        inventory.addActor("npc", "record:chest", false);
        require(!run({ Action::Open, "npc" }), "Unapproved pickpocket");
        graph.setAttribute(npc, "Companion", true, false);
        require(run({ Action::Open, "npc" }), "Companion sharing unavailable");
        graph.setAttribute(npc, "Companion", false, false);
        inventory.checkAccess();
        require(
            !inventory.canSee(actor, graph.find("inventory:npc")->mState), "Companion permission survived revocation");
        graph.setAttribute(npc, "Dead", true, false);
        require(run({ Action::Open, "npc" }), "Corpse contents unavailable");
        require(run({ Action::Close }), "Could not close corpse inventory");
        inventory.mLineOfSight = [](Point, Point, std::uint32_t) { return false; };
        require(!run(open), "Access through wall");
        inventory.mLineOfSight = {};
        graph.setAttribute(chest, "Trapped", true, true);
        require(!run(open), "Trapped container opened");
        graph.setAttribute(chest, "Trapped", false, true);
        require(!contents->mState.mResolved, "Opening a world rolled a leveled list");
        graph.setAttribute(chest, "Locked", true, true);
        require(!run(open) && !contents->mState.mResolved, "Locked chest rolled loot");
        graph.setAttribute(chest, "Locked", false, true);
        require(run(open) && graph.totalWeight("inventory:chest") == 8, "Wrong level or stack count");
        const auto hat = findItem(graph, "inventory:chest", "Hat");
        const auto plant = findItem(graph, "inventory:chest", "Plant");
        graph.setAttribute(plant, "Cursed", true, false);
        graph.mOutgoingTransactions.clear();
        const InventoryRequest take{ Action::TakeAll, "inventory:chest" };
        require(!run(take) && graph.totalWeight(bag) == 0, "Partial take-all");
        graph.setAttribute(plant, "Cursed", false, false);
        graph.setAttribute(chest, "Owner", std::string("other"), true);
        require(run(take) && !run(take) && graph.totalWeight(bag) == 8, "Invalid owned take-all");
        require(graph.mOutgoingTransactions.size() == 1, "Failed or empty Take All published a transaction");
        const auto& taken = graph.mOutgoingTransactions.front();
        require(taken.mAcquired && taken.mAction == Action::TakeAll && taken.mActor == actor
                && taken.mItems.size() == 2 && taken.mItems[0].mCount + taken.mItems[1].mCount == 5,
            "Take All did not report both stacks once");
        const auto packet = makeInventoryTransaction(taken, true);
        const auto decoded = readInventoryTransaction(packet);
        require(decoded && decoded->mItems.size() == 2 && decoded->mItems[1].mRecord == taken.mItems[1].mRecord
                && decoded->mItems[0].mCount == taken.mItems[0].mCount && decoded->mAcquired
                && graph.find(decoded->mItems[0].mItem) && graph.find(decoded->mItems[1].mItem),
            "Lost stack in Take All transaction");
        const auto anonymous = readInventoryTransaction(makeInventoryTransaction(taken, false));
        require(anonymous && anonymous->mItems[0].mItem.empty() && anonymous->mItems[1].mItem.empty(),
            "Observer packet exposed private stack IDs");
        for (std::size_t length = 0; length < packet.size(); ++length)
            require(!readInventoryTransaction(std::span(packet).first(length)), "Accepted truncated inventory event");
        const auto& ledger = graph.find(actor)->mMechanics;
        require(ledger.contains("Stolen/hat") && ledger.at("Stolen/hat").at("Owner:other") == Value(1.0)
                && ledger.at("Stolen/plant").at("Owner:other") == Value(4.0),
            "Owned take-all did not record exact stolen counts");
        graph.setAttribute(chest, "Owner", std::string(""), true);
        auto small = contents->mState;
        small.mCapacity = 1;
        graph.put(small);
        require(!run({ Action::Transfer, hat->mState.mId, "inventory:chest", {}, 1, hat->mState.mRevision,
                    small.mRevision }),
            "Container capacity exceeded");
        require(!run({ Action::Equip, hat->mState.mId, {}, "Boots", 1, hat->mState.mRevision }), "Wrong slot accepted");
        require(run({ Action::Equip, hat->mState.mId, {}, "Helmet", 1, hat->mState.mRevision })
                && graph.equipped(actor, "Helmet") == hat,
            "Equipped stack lost identity");
        require(!run({ Action::Drop, hat->mState.mId, {}, {}, 1, hat->mState.mRevision }), "Removed equipped item");
        require(run({ Action::Unequip, hat->mState.mId, {}, "Helmet", 1, hat->mState.mRevision }), "Unequip failed");

        const InventoryRequest split{ Action::Split, plant->mState.mId, {}, {}, 2, plant->mState.mRevision };
        require(run(split) && !run(split), "Stale split accepted");
        ObjectPtr other;
        for (const auto& [id, node] : graph.objects())
            if (node != plant && node->mState.mParent == bag && node->mState.mName == "Plant")
                other = node;
        require(other && other->mPrivate == plant->mPrivate && graph.totalWeight(bag) == 8, "Split lost data");
        const auto merge = [&] {
            return run({ Action::Merge, other->mState.mId, plant->mState.mId, {}, 2, other->mState.mRevision,
                plant->mState.mRevision });
        };
        graph.setAttribute(other, "custom", true, false);
        require(!merge(), "Merged different script data");
        graph.setAttribute(other, "custom", {}, false);
        require(merge() && !other->mValid && plant->mState.mStack->mCount == 4, "Merge lost items");

        // A partial deposit must not combine stacks that carry different private script data.
        small.mCapacity = 8;
        small.mRevision = contents->mState.mRevision;
        graph.put(small);
        const auto deposit = [&] {
            return run({ Action::Transfer, plant->mState.mId, contents->mState.mId, {}, 1, plant->mState.mRevision,
                contents->mState.mRevision });
        };
        require(deposit(), "Could not deposit one unit");
        const auto separate = findItem(graph, "inventory:chest", "Plant");
        graph.setAttribute(separate, "custom", true, false);
        require(deposit() && separate->mState.mStack->mCount == 1 && graph.totalWeight("inventory:chest") == 2,
            "Transfer combined incompatible stacks");
        graph.setAttribute(separate, "custom", {}, false);
        require(!run(take), "Accepted Take All using the original chest revision");
        require(run({ .mAction = Action::TakeAll, .mTarget = "inventory:chest", .mRevision = contents->mState.mRevision })
                && plant->mState.mStack->mCount == 4 && graph.totalWeight("inventory:chest") == 0,
            "Take All did not combine both units into the existing stack");
        require(
            run({ Action::Use, plant->mState.mId, {}, {}, 1, plant->mState.mRevision }) && graph.totalWeight(bag) == 7,
            "Use count");
        const InventoryRequest create{ Action::Create, "record:plant" };
        require(!run(create) && inventory.execute(actor, create, true), "Create permissions");
        const InventoryRequest destroy{ Action::Destroy, plant->mState.mId, {}, {}, 1, plant->mState.mRevision };
        require(!run(destroy) && inventory.execute(actor, destroy, true), "Destroy permissions");
        auto remote = chest->mState;
        remote.mPosition.mX = 400;
        graph.put(remote);
        inventory.checkAccess();
        require(!inventory.canSee(actor, contents->mState) && !run(open), "Out-of-range chest");
        require(!readInventoryRequest(makeInventoryRequest(create)), "Create exposed over network");
        auto bytes = makeInventoryRequest(split);
        for (std::size_t i = 0; i < bytes.size(); ++i)
            require(!readInventoryRequest(std::span(bytes).first(i)), "Accepted truncated inventory packet");

        require(run({ Action::Equip, hat->mState.mId, {}, "Helmet", 1, hat->mState.mRevision }),
            "Could not equip item for placement");
        const auto feet = graph.find(actor)->mState.mPosition;
        const Point surface{ feet.mX + 60, feet.mY, feet.mZ + 30 };
        InventoryRequest place{ Action::Drop, hat->mState.mId, {}, "Helmet", 1, hat->mState.mRevision };
        place.mSequence = 42;
        place.mFocus.mHit = surface;
        const auto placement = readInventoryRequest(makeInventoryRequest(place));
        require(placement && placement->mFocus.mHit == surface && !run(*placement), "Accepted an unsupported placement");
        bool blocked = true;
        Point normal{ 0, 0, 1 };
        graph.mInteractionRay = [&](const ObjectPtr&, Point start, Point end) -> std::optional<Physics::Hit> {
            if (start.mX == surface.mX)
                return Physics::Hit{ surface, normal, 0.5f };
            if (start.mZ == feet.mZ + 20 && end.mZ == start.mZ - 1000000)
                return Physics::Hit{ { feet.mX, feet.mY, feet.mZ - 4 }, { 0, 0, 1 }, 0.1f };
            if (blocked)
                return Physics::Hit{ start, normal, 0 };
            return {};
        };
        require(!run(place), "Placed through a wall");
        blocked = false;
        normal = { 1, 0, 0 };
        require(!run(place), "Placed on a vertical surface");
        normal = { 0, 0, 1 };
        place.mFocus.mHit->mX += 1000;
        require(!run(place) && graph.equipped(actor, "Helmet") == hat, "Remote placement changed equipment");
        require(run(*placement) && !graph.equipped(actor, "Helmet") && hat->mState.mPosition == surface
                && hat->mState.mStack->mSlot.empty() && graph.mOutgoingTransactions.back().mPosition == surface,
            "Failed to place an equipped item on a visible surface");
        require(run({ Action::Drop, plant->mState.mId, {}, {}, 1, plant->mState.mRevision })
                && plant->mState.mStack->mCount == 1 && plant->mState.mParent == bag
                && graph.mOutgoingTransactions.back().mPosition == Point{ feet.mX, feet.mY, feet.mZ - 4 },
            "Ground drop did not split the stack at the actor's feet");
        graph.mInteractionRay = {};
    }
}

void verifyInventory(const Network::Content::Config& config)
{
    verifyContentMigration();
    verifyInventoryAccess(config);
    verifySneaking(config);
    verifyTheft(config);
    verifyTransactions(config);
    verifyConsole(config, SessionMode::Private);
    verifyConsole(config, SessionMode::Multiplayer);
    verifyLevelUp(config);
    verifyServiceTime(config, SessionMode::Private);
    verifyServiceTime(config, SessionMode::Multiplayer);
    verifyCommerce(config);
    verifyActorStats(config);
    verifyEquipmentCoverage(config);
    verifyScriptInventory(config);
    Transport transport;
    WorldSave save{ "network-test-inventory", config };
    auto scripts = recordFixture();
    scripts->mSources.push_back({ ScriptKind::Server, "scripts/records.v2.lua", R"(
        local service = Numidium.Services.RecordService
        local hat = service:GetRecord("test:replica")
        if hat then
            assert(hat.Revision == 2 and hat.Value == 123 and hat.Name == "Saved")
        else
            hat = service:CreateRecord("test:replica", service:GetRecord("hat"), {Name = "New"})
            service:UpdateRecord(hat, {Name = "Saved", Value = 123})
        end

        local catalog = Numidium.Morrowind.Records
        Numidium.Services.PlayerService.PlayerAdded:Connect(function(player)
            local actor = player.Actor
            local suffix = actor.Id
            local stats = actor.Morrowind.Stats
            local block = stats.Skills.Block

            assert(block == actor.Morrowind.Stats.Skills.Block and not stats.Attributes.Block)
            assert(not pcall(function() block.Base = -1 end))
            assert(not pcall(function() block.Progress = 0.2 end))

            if catalog.Spells:Get("lesson:" .. suffix) then
                return
            end

            block.Changed:Connect(function()
                actor:SetAttribute("StatObserved", true, true)
            end)

            stats.Attributes.Agility.Base = 47
            block.Base = 8
            assert(block:Use(0.1))
            assert(block.Progress > 0 and block.Progress < 1)
            assert(block:AddExperience(1.25))
            assert(block.Base == 9 and block.Modified == 9)
            stats.Level = 4
            stats.Magicka.Current = 31

            local spell = catalog.Spells:CreateDraft(catalog.Spells:Get("heal"))
            spell.RecordId = "lesson:" .. suffix
            local learned = catalog.Spells:Create(spell)
            local combat = Numidium.Services.CombatService
            assert(combat:LearnSpell(player.Actor, learned))
            assert(not combat:LearnSpell(player.Actor, learned))
            assert(combat:ForgetSpell(player.Actor, learned))
            assert(not combat:ForgetSpell(player.Actor, learned))
            assert(combat:LearnSpell(player.Actor, learned))

            local magic = catalog.Enchantments:CreateDraft()
            magic.Charge = 30
            magic.Type = 2
            magic.RecordId = "effect:" .. suffix
            magic.Effects:Add(catalog.MagicEffects:Get("heal"), {Duration = 7, Min = 1, Max = 4})
            local armor = catalog.Armor:CreateDraft(catalog.Armor:Get("hat"))
            armor.Name = "Private hat"
            armor.RecordId = "private:" .. suffix
            armor.Weight = 0
            armor.Enchantment = catalog.Enchantments:Create(magic)
            local created = catalog.Armor:Create(armor)
            assert(Numidium.Services.InventoryService:Execute(player.Actor, "Create", created.RecordId))
            assert(Numidium.Services.InventoryService:Execute(player.Actor, "Create", "mortar"))
            assert(Numidium.Services.InventoryService:Execute(player.Actor, "Create", "leaf"))
        end)
    )" });
    scripts->mSources.push_back({ ScriptKind::Client, "scripts/records_client.v2.lua", R"(
        local service = Numidium.Services.RecordService
        assert(not service.CreateRecord and not service.UpdateRecord)
        assert(not Numidium.Morrowind.Records.Potions.CreateDraft and not Numidium.Morrowind.Records.Spells.Create)
        local stats = Numidium.Services.PlayerService.LocalPlayer.Actor.Morrowind.Stats
        local block = stats.Skills.Block

        assert(block.Base == 9 and block.Modified == 9 and block.Progress > 0.25)
        assert(stats.Level == 4, "Expected saved level 4, got " .. tostring(stats.Level))
        assert(stats.Attributes.Agility.Base == 47, "Missing Agility override")
        assert(stats.Magicka.Current == 31 and stats.Magicka.Maximum == 100)
        assert(not block.Use and not block.AddExperience and not stats.SetReplicationScope)
        assert(not pcall(function() block.Base = 99 end))

        local record = service:GetRecord("Test:Replica")
        assert(record == Numidium.Morrowind.Records.Armor:Get("test:replica"))
        assert(record.Name == "Saved" and record.Value == 123 and record.Weight == 4)
        assert(record:IsA("ArmorRecord") and record.IsDynamic and record.Revision == 2)
    )" });
    const auto world = fixture(config, false, scripts);
    const auto account = AccountId::generate();
    const auto hello = makeHello(world.fingerprint(), account);
    const auto wait = [&](Server& server, Client& first, Client* second, auto ready) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(4);
        while (std::chrono::steady_clock::now() < deadline)
        {
            transport.poll();
            server.poll();
            first.poll();
            if (second)
                second->poll();
            if (ready())
                return;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        throw std::runtime_error("Inventory replication timed out");
    };
    std::string hatId;
    std::optional<CharacterId> original;
    {
        Server server(transport, config.mPort, world, save);
        save.mConfig.mWorldId = server.worldId();
        Client first(transport, config.mPort, hello);
        Client second(transport, config.mPort, makeHello(world.fingerprint(), AccountId::generate()));
        first.world()->mRecords = scripts->mRecords;
        second.world()->mRecords = scripts->mRecords;
        const auto both = [&](auto ready) { wait(server, first, &second, ready); };
        both([&] { return first.connected() && second.connected(); });
        const auto subject = "actor:" + std::to_string(*first.actorId());
        both([&] {
            const auto own = first.world()->find(subject);
            const auto remote = second.world()->find(subject);
            return own && remote && own->mState.mAttributes.contains("StatObserved");
        });
        const auto& ownStats = first.world()->find(subject)->mState;
        const auto& otherStats = second.world()->find(subject)->mState;
        require(ownStats.mMorrowind && ownStats.mMorrowind->mStats
                && ownStats.mMorrowind->mStats->at("Block").mProgress > 0.25
                && otherStats.mMorrowind && !otherStats.mMorrowind->mStats
                && !otherStats.mAttributes.contains("LevelProgress") && !otherStats.mAttributes.contains("Block")
                && !otherStats.mAttributes.contains("Agility"),
            "Another player could read private stats");
        {
            // Release the test script inbox before checking the raw transaction results below.
            SessionScripts client(scripts, *server.worldId(), first.assignment()->mCharacter, nullptr,
                SessionMode::Multiplayer, first.world());
        }
        require(second.world()->record("record:test:replica", "Armor") != nullptr, "Missing replicated definition");
        auto& a = *first.world();
        auto& b = *second.world();
        const auto actor = "actor:" + std::to_string(*first.actorId());
        const auto bag = "inventory:" + actor;
        const auto other = "inventory:actor:" + std::to_string(*second.actorId());
        require(!b.find(bag) && !a.find(other) && !a.find("inventory:chest"), "Leaked private inventory");
        both([&] { return findItem(a, bag, "Private hat") && findItem(b, other, "Private hat")
                && std::ranges::find(a.mSpells, "lesson:" + actor) != a.mSpells.end(); });
        const auto magic = a.record("record:effect:" + actor, "Enchantments");
        require(magic && magic->mDefinition->mRows.at("Effects").front().at("Duration") == Value(7.)
                && a.record("record:lesson:" + actor, "Spells") && a.record("record:private:" + actor, "Armor")
                && !b.find("record:lesson:" + actor) && !b.find("record:effect:" + actor) && !b.find("record:private:" + actor),
            "Missing or leaked private record dependencies");
        const auto playerId = "player:" + std::to_string(*first.actorId());
        const auto user = a.find(playerId);
        require(first.requestActivation("987"), "Could not request dialogue");
        both([&] { return user->mState.mInteraction.has_value(); });
        const auto page = *user->mState.mInteraction;
        require(!b.find(playerId)->mState.mInteraction && page.mText == "Welcome to the guild"
                && page.mOptions == std::vector<std::string>{ "guild", "Persuasion" },
            "Private or scripted dialogue exposed");
        a.mChoice = InteractionChoice{ page.mRevision, 1 };
        both([&] { return user->mState.mInteraction->mText == "Friends"; });
        a.mChoice = InteractionChoice{ page.mRevision, 0 };
        const auto owner = a.observe();
        const auto observer = b.observe();
        unsigned sequence = 0;
        const auto apply = [&](InventoryRequest request, bool expected = true) {
            request.mSequence = ++sequence;
            first.send(makeInventoryRequest(request));
            both([&] { return !owner->mResults.empty(); });
            const auto result = owner->mResults.front();
            owner->mResults.pop_front();
            require(result.mSequence == sequence && result.mApplied == expected, "Unexpected transaction result");
        };
        apply({ Action::Open, "chest" }, false);
        require(user->mState.mInteraction.has_value() && !a.find("inventory:chest"),
            "A stale reply or container activation bypassed a blocking dialogue");
        a.mChoice = InteractionChoice{ user->mState.mInteraction->mRevision, 0 };
        both([&] { return !user->mState.mInteraction; });
        apply({ Action::Open, "chest" });
        require(!b.find("inventory:chest") && !b.find("record:hat"), "Observer learned private contents");
        second.send(makeInventoryRequest({ .mAction = Action::Open, .mTarget = "chest", .mSequence = 1 }));
        both([&] { return b.totalWeight("inventory:chest") == 8; });
        const auto hat = findItem(a, "inventory:chest", "Hat");
        require(bool(hat), "Missing chest item");
        hatId = hat->mState.mId;
        apply({ Action::Transfer, hatId, bag, {}, 1, 0, a.find(bag)->mState.mRevision });
        second.send(makeInventoryRequest(
            { .mAction = Action::Transfer, .mTarget = hatId, .mDestination = other, .mSequence = 2 }));
        both([&] { return observer->mResults.size() == 2; });
        require(!observer->mResults.back().mApplied && !b.find(hatId) && a.find(hatId) == hat, "Double take");
        apply({ Action::Equip, hatId, {}, "Helmet", 1, 1 });
        both([&] { return b.find("equipment:" + actor)->mState.mSlots.contains("Helmet"); });
        require(!b.find(hatId) && a.equipped(actor, "Helmet") == hat, "Equipment privacy");
        const auto source = findItem(a, "inventory:chest", "Plant");
        require(bool(source), "Missing plant");
        // Both players request a unit against the same original stack revision.
        // A partial take leaves the same stack ID and enough items for the stale request.
        const auto shared = findItem(b, "inventory:chest", "Plant");
        require(shared && shared->mState.mStack->mCount == 4, "Missing shared stack");
        const InventoryRequest stale{ Action::Transfer, shared->mState.mId, other, {}, 1, shared->mState.mRevision,
            b.find(other)->mState.mRevision, 3 };
        const auto take = [&](unsigned count) {
            apply({ Action::Transfer, source->mState.mId, bag, {}, count, source->mState.mRevision,
                a.find(bag)->mState.mRevision });
            return a.find(owner->mTransactions.back().mItems.front().mItem);
        };
        const auto firstUnit = take(1);
        require(firstUnit && firstUnit->mState.mParent == bag && firstUnit->mState.mStack->mCount == 1,
            "Partial take did not return the new stack");
        both([&] { return shared->mState.mStack->mCount == 3; });
        second.send(makeInventoryRequest(stale));
        both([&] { return observer->mResults.size() == 3; });
        require(!observer->mResults.back().mApplied && !findItem(b, other, "Plant")
                && shared->mState.mStack->mCount == 3 && shared->mState.mRevision != stale.mRevision,
            "Stale selection took items from a changed stack");
        const auto chest = a.find("inventory:chest");
        apply({ Action::Transfer, firstUnit->mState.mId, chest->mState.mId, {}, 1, firstUnit->mState.mRevision,
            chest->mState.mRevision });
        both([&] { return shared->mState.mStack->mCount == 4; });
        require(!firstUnit->mValid && source->mState.mStack->mCount == 4,
            "Returning one unit failed to restore the original stack");
        const auto plant = take(1);
        require(plant && take(1) == plant && plant->mState.mStack->mCount == 2 && source->mState.mStack->mCount == 2,
            "Repeated partial takes did not grow the same stack");
        require(take(2) == plant && plant->mState.mStack->mCount == 4 && !source->mValid,
            "Taking the remainder lost the destination identity or duplicated the source");
        require(observer->mTransactions.empty(), "Private transfers or equipment leaked to another client");
        require(owner->mTransactions.size() == 7 && owner->mTransactions.back().mSequence == sequence
                && owner->mTransactions.back().mAcquired && owner->mTransactions.back().mItems.front().mCount == 2,
            "Owner missed transfer or received a rejected request");
        apply({ Action::Drop, plant->mState.mId, {}, {}, 2, plant->mState.mRevision });
        const auto cell = "cell:" + config.mCell;
        both([&] { return bool(findItem(b, cell, "Plant")); });
        const auto drop = findItem(a, cell, "Plant");
        require(drop && drop->mState.mStack->mCount == 2, "Public drop");
        apply({ Action::Pickup, drop->mState.mId, {}, {}, 1, drop->mState.mRevision });
        apply({ Action::Close });
        both([&] { return observer->mTransactions.size() >= 2; });
        const auto& events = observer->mTransactions;
        require(events.size() == 2 && events[0].mAction == Action::Drop && events[0].mItems.front().mCount == 2
                && events[1].mAction == Action::Pickup && events[1].mItems.front().mCount == 1
                && events[1].mActor == actor && !events[1].mSequence && events[1].mItems.front().mRecord == "record:plant",
            "Observer missed public pickup or drop");
        require(owner->mTransactions.size() == 9 && owner->mTransactions.back().mAcquired,
            "Duplicate or missing owner feedback");
        require(!a.find("inventory:chest"), "Close left contents visible");
        first.send(makeInventoryRequest({ .mAction = Action::Open, .mTarget = "chest", .mSequence = sequence }));
        both([&] { return !owner->mResults.empty(); });
        require(!owner->mResults.back().mApplied, "Replay accepted");
        owner->mResults.pop_back();

        // Brew privately, then publish the stack in the cell and consume it on the other client.
        const auto mortar = findItem(a, bag, "Mortar");
        const auto leaf = findItem(a, bag, "Leaf");
        require(mortar && leaf, "Missing multiplayer brewing supplies");
        apply({ Action::Use, mortar->mState.mId, {}, {}, 1, mortar->mState.mRevision });
        both([&] { return user->mState.mInteraction && user->mState.mInteraction->mData.contains("Alchemy"); });
        a.mChoice = InteractionChoice{ user->mState.mInteraction->mRevision, 2, {},
            { "Test tonic", "1", mortar->mState.mId, "", "", "", plant->mState.mId, leaf->mState.mId } };
        both([&] { return findItem(a, bag, "Test tonic") && user->mState.mInteraction
                    && user->mState.mInteraction->mData.contains("Made"); });
        const auto tonic = findItem(a, bag, "Test tonic");
        const auto definition = tonic->mState.mRecord;
        require(!b.find(definition), "Private potion definition leaked before drop");
        a.mChoice = InteractionChoice{ user->mState.mInteraction->mRevision, 1 };
        both([&] { return !user->mState.mInteraction; });
        apply({ Action::Drop, tonic->mState.mId, {}, {}, 1, tonic->mState.mRevision });
        both([&] { return findItem(b, cell, "Test tonic") && b.record(definition, "Potions"); });
        const auto visible = findItem(b, cell, "Test tonic");
        require(visible->mState.mRecord == definition
                && b.record(definition, "Potions")->mDefinition->mRows.at("Effects").front().at("EffectId")
                    == Value(std::string("heal")),
            "Observer received a potion without its effects");
        second.send(makeInventoryRequest({ .mAction = Action::Pickup, .mTarget = visible->mState.mId,
            .mRevision = visible->mState.mRevision, .mSequence = 4 }));
        both([&] { return bool(findItem(b, other, "Test tonic")); });
        const auto acquired = findItem(b, other, "Test tonic");
        second.send(makeInventoryRequest({ .mAction = Action::Use, .mTarget = acquired->mState.mId,
            .mRevision = acquired->mState.mRevision, .mSequence = 5 }));
        both([&] { return !findItem(b, other, "Test tonic") && observer->mResults.size() >= 5; });
        require(observer->mResults.back().mApplied, "Second player could not use a crafted potion");
        require(server.saveIfDue(std::chrono::steady_clock::now() + multiplayerSaveInterval), "Missing inventory save");
        original = first.assignment()->mCharacter;
    }
    {
        Server server(transport, config.mPort, world, save);
        Client first(transport, config.mPort, hello);
        first.world()->mRecords = scripts->mRecords;
        wait(server, first, nullptr, [&] { return first.connected(); });
        {
            // Release the test script inbox before checking the raw transaction results below.
            SessionScripts client(scripts, *server.worldId(), first.assignment()->mCharacter, nullptr,
                SessionMode::Multiplayer, first.world());
        }
        const auto actor = "actor:" + std::to_string(*first.actorId());
        auto& graph = *first.world();
        require(
            graph.find("paper:69") && std::get<double>(graph.find("paper:69")->mState.mAttributes.at("Index")) == 69,
            "Multi-page world inventory lost its last stack");
        require(graph.find(hatId) && graph.equipped(actor, "Helmet") == graph.find(hatId)
                && graph.totalWeight("inventory:" + actor) == 6 && graph.totalWeight("cell:" + config.mCell) == 1,
            "Save lost inventory, equipment or drops");
        first.send(makeInventoryRequest({ .mAction = Action::Open, .mTarget = "chest", .mSequence = 1 }));
        wait(server, first, nullptr, [&] { return !graph.mInventoryResults.empty(); });
        require(graph.find("inventory:chest") && graph.totalWeight("inventory:chest") == 0, "Empty chest rerolled");
    }

    // Even on the same account, a fresh world cannot admit a character from another world.
    save.mConfig.mWorldId.reset();
    std::optional<CharacterId> created;
    {
        Server early(transport, config.mPort, fixture(config, false, scripts), save);
        save.mConfig.mWorldId = early.worldId();
        Client leaving(transport, config.mPort, hello, true);
        leaving.world()->mRecords = scripts->mRecords;
        wait(early, leaving, nullptr, [&] { return leaving.choosingCharacter(); });
        require(leaving.characters().empty(), "New world exposed a character from a different world");
        leaving.selectCharacter(*original);
        wait(early, leaving, nullptr, [&] { return leaving.choosingCharacter(); });
        leaving.createCharacter("Walker");
        wait(early, leaving, nullptr, [&] { return leaving.connected(); });
        created = leaving.assignment()->mCharacter;
        require(created != original, "Reused the character from the original world");
    }
    {
        Server resumed(transport, config.mPort, fixture(config, false, scripts), save);
        Client joined(transport, config.mPort, hello);
        joined.world()->mRecords = scripts->mRecords;
        wait(resumed, joined, nullptr, [&] { return joined.connected(); });
        const auto actor = "actor:" + std::to_string(*joined.actorId());
        require(joined.assignment()->mCharacter == created
                && findItem(*joined.world(), "inventory:" + actor, "Private hat"),
            "Early quit lost the character or generated equipment");
    }
}
