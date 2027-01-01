#pragma once

#include <components/misc/strings/algorithm.hpp>

#include <iterator>
#include <string_view>

namespace OBScript::TES4
{
    // Numeric facts from UESP Oblivion Mod:Script Functions (Oblivion.exe).
    // Condition availability and FormID positions checked against xEdit wbDefinitionsTES4.
    // The executable index column is NOT a function ID. Console commands have their own namespace.
    inline constexpr unsigned opcodeBase = 0x1000;

    struct Function
    {
        unsigned mId;
        std::string_view mName;
        std::string_view mAlias;
        std::string_view mParameters; // comma separated, ? marks optional arguments
        bool mReference;
        int mConditionForms; // -1 if not a CTDA function, otherwise FormID bit mask
    };

    inline constexpr Function functions[] = {
        { 0, "MessageBox", "", "String", false, -1 },
        { 1, "GetDistance", "", "ObjectReference", true, 1 },
        { 2, "AddItem", "", "InventoryObject,Integer", true, -1 },
        { 3, "SetEssential", "", "ActorBase,Integer?", false, -1 },
        { 4, "Rotate", "", "Axis,Integer", true, -1 },
        { 5, "GetLocked", "", "", true, 0 },
        { 6, "GetPos", "", "Axis", true, 0 },
        { 7, "SetPos", "", "Axis,Float", true, -1 },
        { 8, "GetAngle", "", "Axis", true, 0 },
        { 9, "SetAngle", "", "Axis,Float", true, -1 },
        { 10, "GetStartingPos", "", "Axis", true, 0 },
        { 11, "GetStartingAngle", "", "Axis", true, 0 },
        { 12, "GetSecondsPassed", "", "", false, 0 },
        { 13, "Activate", "", "ObjectReference?,Integer?", true, -1 },
        { 14, "GetActorValue", "GetAV", "ActorValue", true, 0 },
        { 15, "SetActorValue", "SetAV", "ActorValue,Integer", true, -1 },
        { 16, "ModActorValue", "ModAV", "ActorValue,Integer", true, -1 },
        { 17, "SetAtStart", "", "", true, -1 },
        { 18, "GetCurrentTime", "", "", false, 0 },
        { 19, "PlayGroup", "", "AnimationGroup,Integer", true, -1 },
        { 20, "LoopGroup", "", "AnimationGroup,Integer,Integer", true, -1 },
        { 21, "SkipAnim", "", "", true, -1 },
        { 22, "StartCombat", "", "Actor", true, -1 },
        { 23, "StopCombat", "", "", true, -1 },
        { 24, "GetScale", "", "", true, 0 },
        { 25, "UnusedFunction1", "", "", true, -1 },
        { 26, "UnusedFunction2", "", "", true, -1 },
        { 27, "GetLineOfSight", "GetLOS", "ObjectReference", true, 1 },
        { 28, "AddSpell", "", "SpellItem", true, -1 },
        { 29, "RemoveSpell", "", "SpellItem", true, -1 },
        { 30, "Cast", "", "MagicItem,ObjectReference", true, -1 },
        { 31, "GetButtonPressed", "", "", false, -1 },
        { 32, "GetInSameCell", "", "ObjectReference", true, 1 },
        { 33, "Enable", "", "", true, -1 },
        { 34, "Disable", "", "", true, -1 },
        { 35, "GetDisabled", "", "", true, 0 },
        { 36, "MenuMode", "", "Integer?", false, 0 },
        { 37, "PlaceAtMe", "", "Object,Integer?,Integer?,Integer?", true, -1 },
        { 38, "PlaySound", "", "Sound", false, -1 },
        { 39, "GetDisease", "", "", true, 0 },
        { 40, "GetVampire", "", "", true, 0 },
        { 41, "GetClothingValue", "", "", true, 0 },
        { 42, "SameFaction", "", "Actor", true, 1 },
        { 43, "SameRace", "", "Actor", true, 1 },
        { 44, "SameSex", "", "Actor", true, 1 },
        { 45, "GetDetected", "", "Actor", true, 1 },
        { 46, "GetDead", "", "", true, 0 },
        { 47, "GetItemCount", "", "InventoryObject", true, 1 },
        { 48, "GetGold", "", "", true, 0 },
        { 49, "GetSleeping", "", "", true, 0 },
        { 50, "GetTalkedToPC", "", "", true, 0 },
        { 51, "Say", "", "Topic,Integer?,NPC?,Integer?,Integer?", true, -1 },
        { 52, "SayTo", "", "Actor,Topic,Integer?", true, -1 },
        { 53, "GetScriptVariable", "", "ObjectReference,VariableName", false, 1 },
        { 54, "StartQuest", "", "Quest", false, -1 },
        { 55, "StopQuest", "", "Quest", false, -1 },
        { 56, "GetQuestRunning", "GetQR", "Quest", false, 1 },
        { 57, "SetStage", "", "Quest,QuestStage", false, -1 },
        { 58, "GetStage", "", "Quest", false, 1 },
        { 59, "GetStageDone", "", "Quest,QuestStage", false, 1 },
        { 60, "GetFactionRankDifference", "", "Faction,Actor", true, 3 },
        { 61, "GetAlarmed", "", "", true, 0 },
        { 62, "IsRaining", "", "", false, 0 },
        { 63, "GetAttacked", "", "", true, 0 },
        { 64, "GetIsCreature", "", "", true, 0 },
        { 65, "GetLockLevel", "", "", true, 0 },
        { 66, "GetShouldAttack", "", "Actor", true, 1 },
        { 67, "GetInCell", "", "Cell", true, 1 },
        { 68, "GetIsClass", "", "Class", true, 1 },
        { 69, "GetIsRace", "", "Race", true, 1 },
        { 70, "GetIsSex", "", "Sex", true, 0 },
        { 71, "GetInFaction", "", "Faction", true, 1 },
        { 72, "GetIsID", "", "Object", true, 1 },
        { 73, "GetFactionRank", "", "Faction", true, 1 },
        { 74, "GetGlobalValue", "", "Global", false, 1 },
        { 75, "IsSnowing", "", "", false, 0 },
        { 76, "GetDisposition", "", "Actor", true, 1 },
        { 77, "GetRandomPercent", "", "", false, 0 },
        { 78, "StreamMusic", "", "String", false, -1 },
        { 79, "GetQuestVariable", "", "Quest,VariableName", false, 1 },
        { 80, "GetLevel", "", "", true, 0 },
        { 81, "GetArmorRating", "", "", true, 0 },
        { 82, "RemoveItem", "", "InventoryObject,Integer", true, -1 },
        { 83, "ModDisposition", "", "Actor,Integer", true, -1 },
        { 84, "GetDeadCount", "", "ActorBase", false, 1 },
        { 85, "ShowMap", "", "MapMarker,Integer?", false, -1 },
        { 86, "StartConversation", "", "Actor,Topic?", true, -1 },
        { 87, "Drop", "", "InventoryObject,Integer", true, -1 },
        { 88, "AddTopic", "", "Topic", false, -1 },
        { 89, "Message", "", "String", false, -1 },
        { 90, "SetAlert", "", "Integer", true, -1 },
        { 91, "GetIsAlerted", "", "", true, 0 },
        { 92, "Look", "", "ObjectReference", true, -1 },
        { 93, "StopLook", "", "", true, -1 },
        { 94, "EvaluatePackage", "evp", "", true, -1 },
        { 95, "Yield", "", "", true, -1 },
        { 96, "EnablePlayerControls", "", "", false, -1 },
        { 97, "DisablePlayerControls", "", "", false, -1 },
        { 98, "GetPlayerControlsDisabled", "", "", false, 0 },
        { 99, "GetHeadingAngle", "", "ObjectReference", true, 1 },
        { 100, "PickIdle", "", "", true, -1 },
        { 101, "IsWeaponOut", "", "", true, 0 },
        { 102, "IsTorchOut", "", "", true, 0 },
        { 103, "IsShieldOut", "", "", true, 0 },
        { 104, "IsYielding", "", "", true, 0 },
        { 105, "IsActionRef", "", "ObjectReference", true, -1 },
        { 106, "IsFacingUp", "", "", true, 0 },
        { 107, "GetKnockedState", "", "", true, 0 },
        { 108, "GetWeaponAnimType", "", "", true, 0 },
        { 109, "GetWeaponSkillType", "", "", true, 0 },
        { 110, "GetCurrentAIPackage", "", "", true, 0 },
        { 111, "IsWaiting", "", "", true, 0 },
        { 112, "IsIdlePlaying", "", "", true, 0 },
        { 113, "CompleteQuest", "", "Quest", false, -1 },
        { 114, "Lock", "", "Integer?,Integer?", true, -1 },
        { 115, "UnLock", "", "Integer?", true, -1 },
        { 116, "GetCrimeGold", "", "", true, 0 },
        { 117, "SetCrimeGold", "", "Integer", true, -1 },
        { 118, "ModCrimeGold", "", "Integer", true, -1 },
        { 119, "GetCrimeKnown", "", "CrimeType,Actor,Actor", true, -1 },
        { 120, "PositionWorld", "PosWorld", "Float,Float,Float,Float,WorldSpace", true, -1 },
        { 121, "PositionCell", "PosCell", "Float,Float,Float,Float,Cell", true, -1 },
        { 122, "GetCrime", "", "Actor,CrimeType?", true, 1 },
        { 123, "PayFine", "", "", true, -1 },
        { 124, "PayFineThief", "", "", true, -1 },
        { 125, "IsGuard", "", "", true, 0 },
        { 126, "GoToJail", "", "", true, -1 },
        { 127, "CanPayCrimeGold", "", "", true, 0 },
        { 128, "GetFatiguePercentage", "GetFatigue", "", true, 0 },
        { 129, "GetPCIsClass", "", "Class", false, 1 },
        { 130, "GetPCIsRace", "", "Race", false, 1 },
        { 131, "GetPCIsSex", "", "Sex", false, 0 },
        { 132, "GetPCInFaction", "", "Faction", false, 1 },
        { 133, "SameFactionAsPC", "", "", true, 0 },
        { 134, "SameRaceAsPC", "", "", true, 0 },
        { 135, "SameSexAsPC", "", "", true, 0 },
        { 136, "GetIsReference", "", "ObjectReference", true, 1 },
        { 137, "SetFactionRank", "", "Faction,Integer", true, -1 },
        { 138, "ModFactionRank", "", "Faction,Integer", true, -1 },
        { 139, "KillActor", "kill", "Actor?", true, -1 },
        { 140, "ResurrectActor", "resurrect", "Integer?", true, -1 },
        { 141, "IsTalking", "", "", true, 0 },
        { 142, "GetWalkSpeed", "GetWalk", "", true, 0 },
        { 143, "GetCurrentAIProcedure", "", "", true, 0 },
        { 144, "GetTrespassWarningLevel", "", "", true, 0 },
        { 145, "IsTrespassing", "", "", true, 0 },
        { 146, "IsInMyOwnedCell", "", "", true, 0 },
        { 147, "GetWindSpeed", "", "", false, 0 },
        { 148, "GetCurrentWeatherPercent", "getweatherpct", "", false, 0 },
        { 149, "GetIsCurrentWeather", "getweather", "Weather", false, 1 },
        { 150, "IsContinuingPackagePCNear", "", "", true, 0 },
        { 151, "AddScriptPackage", "", "AIPackage", true, -1 },
        { 152, "RemoveScriptPackage", "", "", true, -1 },
        { 153, "CanHaveFlames", "", "", true, 0 },
        { 154, "HasFlames", "", "", true, 0 },
        { 155, "AddFlames", "", "", true, -1 },
        { 156, "RemoveFlames", "", "", true, -1 },
        { 157, "GetOpenState", "", "", true, 0 },
        { 158, "MoveToMarker", "MoveTo", "ObjectReference,Float?,Float?,Float?", true, -1 },
        { 159, "GetSitting", "", "", true, 0 },
        { 160, "GetFurnitureMarkerID", "", "", true, 0 },
        { 161, "GetIsCurrentPackage", "", "AIPackage", true, 1 },
        { 162, "IsCurrentFurnitureRef", "", "ObjectReference", true, 1 },
        { 163, "IsCurrentFurnitureObj", "", "Furniture", true, 1 },
        { 164, "SetSize", "CSize", "Float", true, -1 },
        { 165, "RemoveMe", "", "Container?", true, -1 },
        { 166, "DropMe", "", "", true, -1 },
        { 167, "GetFactionReaction", "", "Faction,Faction", false, -1 },
        { 168, "SetFactionReaction", "", "Faction,Faction,Integer", false, -1 },
        { 169, "ModFactionReaction", "", "Faction,Faction,Integer", false, -1 },
        { 170, "GetDayOfWeek", "", "", false, 0 },
        { 171, "IsPlayerInJail", "", "", false, 0 },
        { 172, "GetTalkedToPCParam", "", "Actor", false, 1 },
        { 173, "RemoveAllItems", "", "Container?,Integer?", true, -1 },
        { 174, "WakeUpPC", "", "Integer?", false, -1 },
        { 175, "IsPCSleeping", "", "", false, 0 },
        { 176, "IsPCAMurderer", "", "", false, 0 },
        { 177, "SetCombatStyle", "setcs", "CombatStyle?", true, -1 },
        { 178, "PlaySound3D", "", "Sound", false, -1 },
        { 179, "SelectPlayerSpell", "spspell", "SpellItem", false, -1 },
        { 180, "GetDetectionLevel", "", "Actor", true, 1 },
        { 181, "IsActorDetected", "", "", true, -1 },
        { 182, "GetEquipped", "", "InventoryObject", true, 1 },
        { 183, "Wait", "", "AIPackage", true, -1 },
        { 184, "StopWaiting", "", "AIPackage", true, -1 },
        { 185, "IsSwimming", "", "", true, 0 },
        { 186, "ScriptEffectElapsedSeconds", "", "", false, -1 },
        { 187, "SetCellPublicFlag", "setpublic", "Cell,Integer", false, -1 },
        { 188, "GetPCSleepHours", "", "", false, -1 },
        { 189, "SetPCSleepHours", "", "Integer", false, -1 },
        { 190, "GetAmountSoldStolen", "", "", false, 0 },
        { 191, "ModAmountSoldStolen", "", "Integer", false, -1 },
        { 192, "CloseCurrentOblivionGate", "", "Integer?", false, -1 },
        { 193, "GetPCExpelled", "", "Faction", false, 1 },
        { 194, "SetPCExpelled", "", "Faction,Integer", false, -1 },
        { 195, "GetPCFactionMurder", "", "Faction", false, 1 },
        { 196, "SetPCFactionMurder", "", "Faction,Integer", false, -1 },
        { 197, "GetPCFactionSteal", "", "Faction", false, 1 },
        { 198, "SetPCFactionSteal", "", "Faction,Integer", false, -1 },
        { 199, "GetPCFactionAttack", "", "Faction", false, 1 },
        { 200, "SetPCFactionAttack", "", "Faction,Integer", false, -1 },
        { 201, "GetPCFactionSubmitAuthority", "", "Faction", false, 1 },
        { 202, "SetPCFactionSubmitAuthority", "", "Faction,Integer", false, -1 },
        { 203, "GetDestroyed", "", "", true, 0 },
        { 204, "SetDestroyed", "", "Integer", true, -1 },
        { 205, "GetActionRef", "getAR", "", true, -1 },
        { 206, "GetSelf", "this", "", true, -1 },
        { 207, "GetContainer", "", "", true, -1 },
        { 208, "GetForceRun", "", "", true, -1 },
        { 209, "SetForceRun", "", "Integer", true, -1 },
        { 210, "GetForceSneak", "", "", true, -1 },
        { 211, "SetForceSneak", "", "Integer", true, -1 },
        { 212, "AdvancePCSkill", "AdvSkill", "ActorValue,Integer", false, -1 },
        { 213, "AdvancePCLevel", "AdvLevel", "", false, -1 },
        { 214, "HasMagicEffect", "", "MagicEffect", true, 0 },
        { 215, "GetDoorDefaultOpen", "", "", true, 0 },
        { 216, "SetDoorDefaultOpen", "", "Integer", true, -1 },
        { 217, "ShowClassMenu", "", "", false, -1 },
        { 218, "ShowRaceMenu", "", "", false, -1 },
        { 219, "ShowBirthSignMenu", "", "", false, -1 },
        { 220, "ShowNameMenu", "", "", false, -1 },
        { 221, "SetOpenState", "", "Integer", true, -1 },
        { 222, "CloseOblivionGate", "", "Integer?", true, -1 },
        { 223, "IsSpellTarget", "", "MagicItem", true, 1 },
        { 224, "GetIsPlayerBirthsign", "GetPBS", "Birthsign", false, 1 },
        { 225, "GetPersuasionNumber", "", "", false, 0 },
        { 226, "VampireFeed", "", "Actor", true, -1 },
        { 227, "HasVampireFed", "", "", true, 0 },
        { 228, "GetIsClassDefault", "", "Class", false, 1 },
        { 229, "GetClassDefaultMatch", "", "", false, 0 },
        { 230, "GetInCellParam", "", "Cell,ObjectReference", false, 3 },
        { 231, "SetInChargen", "", "Integer", false, -1 },
        { 232, "GetCombatTarget", "", "", true, -1 },
        { 233, "GetPackageTarget", "", "", true, -1 },
        { 234, "ShowSpellMaking", "", "", false, -1 },
        { 235, "ShowEnchantment", "", "", false, -1 },
        { 236, "SetGhost", "", "Integer", true, -1 },
        { 237, "GetIsGhost", "", "", true, 0 },
        { 238, "EquipItem", "EquipObject", "InventoryObject,Integer?", true, -1 },
        { 239, "UnequipItem", "UnEquipObject", "InventoryObject,Integer?", true, -1 },
        { 240, "SetClass", "", "Class", true, -1 },
        { 241, "SetUnconscious", "", "Integer", false, -1 },
        { 242, "GetUnconscious", "", "", true, 0 },
        { 243, "SetRestrained", "", "Integer", false, -1 },
        { 244, "GetRestrained", "", "", true, 0 },
        { 245, "ForceFlee", "Flee", "Cell?,ObjectReference?", true, -1 },
        { 246, "GetIsUsedItem", "", "Object", false, 1 },
        { 247, "GetIsUsedItemType", "", "FormType", false, 0 },
        { 248, "ModPCFame", "", "Integer", false, -1 },
        { 249, "GetPCFame", "", "", false, 0 },
        { 250, "ModPCInfamy", "", "Integer", false, -1 },
        { 251, "GetPCInfamy", "", "", false, 0 },
        { 252, "SetPCFame", "", "Integer", false, -1 },
        { 253, "SetPCInfamy", "", "Integer", false, -1 },
        { 254, "GetIsPlayableRace", "", "", true, 0 },
        { 255, "GetOffersServicesNow", "", "", true, 0 },
        { 256, "GetGameSetting", "GetGS", "String", false, -1 },
        { 257, "StopCombatAlarmOnActor", "SCAOnActor", "", true, -1 },
        { 258, "GetUsedItemLevel", "", "", false, 0 },
        { 259, "GetUsedItemActivate", "", "", false, 0 },
        { 260, "SetWeather", "sw", "Weather,Integer?", false, -1 },
        { 261, "ForceTakeCover", "TakeCover", "Actor,Integer", true, -1 },
        { 262, "ModBarterGold", "", "Integer", true, -1 },
        { 263, "SetBarterGold", "", "Integer", true, -1 },
        { 264, "GetBarterGold", "", "", true, 0 },
        { 265, "IsTimePassing", "", "", false, 0 },
        { 266, "IsPleasant", "", "", false, 0 },
        { 267, "IsCloudy", "", "", false, 0 },
        { 268, "TrapUpdate", "", "", false, -1 },
        { 269, "SetQuestObject", "", "Object,Integer", false, -1 },
        { 270, "ForceActorValue", "ForceAV", "ActorValue,Integer", true, -1 },
        { 271, "ModPCSkill", "ModPCS", "ActorValue,Integer", false, -1 },
        { 272, "ModPCAttribute", "ModPCA", "ActorValue,Integer", false, -1 },
        { 273, "EnableFastTravel", "EnableFast", "Integer", false, -1 },
        { 274, "GetArmorRatingUpperBody", "", "", true, 0 },
        { 275, "GetParentRef", "", "", true, -1 },
        { 276, "PlayBink", "", "String,Integer?", false, -1 },
        { 277, "GetBaseActorValue", "GetBaseAV", "ActorValue", true, 0 },
        { 278, "IsOwner", "", "Owner?", true, 1 },
        { 279, "SetOwnership", "", "Owner?", true, -1 },
        { 280, "IsCellOwner", "", "Cell,Owner?", true, 3 },
        { 281, "SetCellOwnership", "", "Cell,Owner?", false, -1 },
        { 282, "IsHorseStolen", "", "", true, 0 },
        { 283, "SetCellFullName", "", "Cell,String", false, -1 },
        { 284, "SetActorFullName", "", "String", true, -1 },
        { 285, "IsLeftUp", "", "", true, 0 },
        { 286, "IsSneaking", "", "", true, 0 },
        { 287, "IsRunning", "", "", true, 0 },
        { 288, "GetFriendHit", "", "Actor", true, 1 },
        { 289, "IsInCombat", "", "", true, 0 },
        { 290, "SetPackDuration", "SPDur", "Float", true, -1 },
        { 291, "PlayMagicShaderVisuals", "PMS", "EffectShader,Float?", true, -1 },
        { 292, "PlayMagicEffectVisuals", "PME", "MagicEffect,Float?", true, -1 },
        { 293, "StopMagicShaderVisuals", "SMS", "EffectShader", true, -1 },
        { 294, "StopMagicEffectVisuals", "SME", "MagicEffect", true, -1 },
        { 295, "ResetInterior", "", "Cell", false, -1 },
        { 296, "IsAnimPlaying", "", "", true, -1 },
        { 297, "SetActorAlpha", "SAA", "Float", true, -1 },
        { 298, "EnableLinkedPathPoints", "", "", true, -1 },
        { 299, "DisableLinkedPathPoints", "", "", true, -1 },
        { 300, "IsInInterior", "", "", true, 0 },
        { 301, "ForceWeather", "fw", "Weather,Integer?", false, -1 },
        { 302, "ToggleActorsAI", "", "", true, -1 },
        { 303, "IsActorsAIOff", "", "", true, -1 },
        { 304, "SetInvestmentGold", "", "Integer", true, -1 },
        { 305, "GetInvestmentGold", "", "", true, 0 },
        { 306, "IsActorUsingATorch", "", "", true, 0 },
        { 307, "SetLevel", "", "Integer,Integer?,Integer?,Integer?", true, -1 },
        { 308, "ResetFallDamageTimer", "", "", true, -1 },
        { 309, "IsXBox", "", "", false, 0 },
        { 310, "GetInWorldspace", "", "WorldSpace", true, 1 },
        { 311, "ModPCMiscStat", "ModPCMS", "Integer,Integer", false, -1 },
        { 312, "GetPCMiscStat", "GetPCMS", "Integer", false, 0 },
        { 313, "IsActorEvil", "", "", true, 0 },
        { 314, "IsActorAVictim", "", "", true, 0 },
        { 315, "GetTotalPersuasionNumber", "", "", false, 0 },
        { 316, "SetScale", "", "Float", true, -1 },
        { 317, "ModScale", "", "Float", true, -1 },
        { 318, "GetIdleDoneOnce", "", "", false, 0 },
        { 319, "KillAllActors", "killall", "Actor?", false, -1 },
        { 320, "GetNoRumors", "", "", true, 0 },
        { 321, "SetNoRumors", "", "Integer", true, -1 },
        { 322, "Dispel", "", "MagicItem", true, -1 },
        { 323, "WhichServiceMenu", "", "", false, 0 },
        { 324, "TriggerHitShader", "ths", "Float?", false, -1 },
        { 325, "RefreshTopicList", "", "", false, -1 },
        { 326, "Reset3DState", "", "", false, -1 },
        { 327, "IsRidingHorse", "", "", true, 0 },
        { 328, "DispelAllSpells", "", "", true, -1 },
        { 329, "IsTurnArrest", "", "", false, 0 },
        { 330, "AddAchievement", "", "Integer", false, -1 },
        { 331, "DuplicateAllItems", "", "Container?,Integer?", true, -1 },
        { 332, "IsInDangerousWater", "", "", true, 0 },
        { 333, "EssentialDeathReload", "", "String", false, -1 },
        { 334, "SetShowQuestItems", "", "Integer", false, -1 },
        { 335, "DuplicateNPCStats", "", "Actor?", true, -1 },
        { 336, "ResetHealth", "", "", true, -1 },
        { 337, "SetIgnoreFriendlyHits", "sifh", "Integer", true, -1 },
        { 338, "GetIgnoreFriendlyHits", "gifh", "", true, 0 },
        { 339, "IsPlayersLastRiddenHorse", "", "", true, 0 },
        { 340, "SetActorRefraction", "sar", "Float", true, -1 },
        { 341, "SetItemValue", "", "Integer", true, -1 },
        { 342, "SetRigidBodyMass", "", "Float", false, -1 },
        { 343, "ShowViewerStrings", "svs", "", true, -1 },
        { 344, "ReleaseWeatherOverride", "rwo", "", false, -1 },
        { 345, "SetAllReachable", "", "Integer", false, -1 },
        { 346, "SetAllVisible", "", "Integer", false, -1 },
        { 347, "SetNoAvoidance", "", "Integer", false, -1 },
        { 348, "SendTrespassAlarm", "", "Actor", true, -1 },
        { 349, "SetSceneIsComplex", "", "Integer", false, -1 },
        { 350, "Autosave", "", "", false, -1 },
        { 351, "StartMasterFileSeekData", "", "", false, -1 },
        { 352, "DumpMasterFileSeekData", "", "", false, -1 },
        { 353, "IsActor", "", "", true, 0 },
        { 354, "IsEssential", "", "", true, 0 },
        { 355, "PreloadMagicEffect", "", "MagicEffect", true, -1 },
        { 356, "ShowDialogSubtitles", "", "Integer?", false, -1 },
        { 357, "ForceCloseOblivionGate", "", "Integer?", false, -1 },
        { 358, "IsPlayerMovingIntoNewSpace", "", "", false, 0 },
        { 359, "CreateFullActorCopy", "", "", true, -1 },
        { 360, "DeleteFullActorCopy", "", "", true, -1 },
        { 361, "GetTimeDead", "", "", true, 0 },
        { 362, "GetPlayerHasLastRiddenHorse", "", "", false, 0 },
        { 363, "PurgeCellBuffers", "pcb", "", false, -1 },
        // Shivering Isles additions, verified against paired SCDA/SCTX in Oblivion.esm.
        { 364, "SetPlayerInSEWorld", "", "Integer", false, -1 },
        { 365, "GetPlayerInSEWorld", "", "", false, 0 },
        { 366, "PushActorAway", "", "Actor,Integer", true, -1 },
        { 367, "SetActorsAI", "", "Integer", true, -1 },
        { 368, "ClearOwnership", "", "", true, -1 },
    };

    // VM values are numeric, including references represented by their FormID.
    // The executable table does not specify return types. Only classify known results.
    constexpr std::string_view resultType(const Function& fn)
    {
        switch (fn.mId)
        {
            case 37: // PlaceAtMe
            case 205: // GetActionRef
            case 206: // GetSelf
            case 207: // GetContainer
            case 232: // GetCombatTarget
            case 233: // GetPackageTarget
            case 275: // GetParentRef
            case 359: // CreateFullActorCopy
                return "Reference";
            case 31: // GetButtonPressed
            case 51: // Say
            case 52: // SayTo
            case 105: // IsActionRef
            case 119: // GetCrimeKnown
            case 167: // GetFactionReaction
            case 181: // IsActorDetected
            case 188: // GetPCSleepHours
            case 208: // GetForceRun
            case 210: // GetForceSneak
            case 296: // IsAnimPlaying
            case 303: // IsActorsAIOff
                return "Number";
            default:
                return fn.mConditionForms >= 0 ? "Number" : "Unspecified";
        }
    }

    struct Event
    {
        unsigned mId;
        std::string_view mName;
        std::string_view mAlias;
        std::string_view mParameters;
        bool mReference;
        bool mSupported;
    };

    inline constexpr Event events[] = {
        { 0, "GameMode", "", "", false, true },
        { 1, "MenuMode", "", "Integer?", false, true },
        { 2, "OnActivate", "", "Actor?", true, true },
        { 3, "OnAdd", "", "Container?", true, false },
        { 4, "OnEquip", "", "Container?", true, false },
        { 5, "OnUnequip", "", "Container?", true, false },
        { 6, "OnDrop", "", "Container?", true, false },
        { 7, "OnYield_unused", "", "Actor?", true, false },
        { 8, "OnHit", "", "Actor?", true, true },
        { 9, "OnHitWith", "", "Object?", true, false },
        { 10, "OnDeath", "", "Actor?", true, true },
        { 11, "OnMurder", "", "Actor?", true, false },
        { 12, "OnKnockout", "", "", true, false },
        { 13, "OnAlarm", "", "CrimeType,Actor?", true, false },
        { 14, "OnAlarmVictim", "", "CrimeType,Actor?", true, false },
        { 15, "OnPackageStart", "", "AIPackage", true, false },
        { 16, "OnPackageDone", "OnPackageEnd", "AIPackage", true, true },
        { 17, "ScriptEffectStart", "", "", true, false },
        { 18, "ScriptEffectFinish", "", "", true, false },
        { 19, "ScriptEffectUpdate", "", "", true, false },
        { 20, "OnPackageChange", "", "AIPackage", true, true },
        { 21, "OnLoad", "", "", true, false },
        { 22, "OnMagicEffectHit", "", "MagicEffect?", true, false },
        { 23, "OnSell", "", "Actor?", true, false },
        { 24, "OnTrigger", "", "ObjectReference?", true, true },
        { 25, "OnStartCombat", "", "Actor?", true, true },
        { 26, "OnTriggerActor", "", "ObjectReference?", true, false },
        { 27, "OnTriggerMob", "", "ObjectReference?", true, false },
        { 28, "OnActorEquip", "", "Object", true, false },
        { 29, "OnActorUnequip", "", "Object", true, false },
        { 30, "OnReset", "", "", true, false },
    };

    static_assert([] {
        for (unsigned i = 0; i < std::size(functions); ++i)
            if (functions[i].mId != i)
                return false;
        for (unsigned i = 0; i < std::size(events); ++i)
            if (events[i].mId != i)
                return false;
        return true;
    }());

    constexpr const Function* find(unsigned id)
    {
        return id < std::size(functions) ? &functions[id] : nullptr;
    }

    inline const Function* find(std::string_view name)
    {
        if (!name.empty())
            for (const auto& fn : functions)
                if (Misc::StringUtils::ciEqual(name, fn.mName) || Misc::StringUtils::ciEqual(name, fn.mAlias))
                    return &fn;
        return nullptr;
    }

    constexpr std::string_view label(unsigned opcode)
    {
        const auto* fn = find(opcode - opcodeBase);
        return fn ? fn->mName : "<unknown>";
    }
}
