#ifndef NUMIDIUM_OBSCRIPT_FUNCTIONS_HPP
#define NUMIDIUM_OBSCRIPT_FUNCTIONS_HPP

#include <components/esm4/script.hpp>

namespace OBScript
{
    struct Signature
    {
        // CTDA/CTDT words containing FormIDs require load-order adjustment.
        unsigned mFormOperands = 0;
        // In SCDA most operands are tagged, but enums use raw 16-bit values.
        bool mLeadingEnum = false;
    };

    constexpr Signature signature(unsigned function)
    {
        switch (function)
        {
            case ESM4::FUN_GetActorValue:
            case ESM4::FUN_GetBaseActorValue:
            case ESM4::FUN_GetIsSex:
            case ESM4::FUN_GetPCIsSex:
            case 15: // SetActorValue
            case 270: // ForceActorValue
            case 19: // PlayGroup
                return { 0, true };
            case ESM4::FUN_GetFactionRankDifference:
            case ESM4::FUN_GetInCellParam:
            case ESM4::FUN_IsCellOwner:
                return { 3 };
            case ESM4::FUN_IsEssential:
            case ESM4::FUN_GetDistance:
            case ESM4::FUN_GetLineOfSight:
            case ESM4::FUN_GetIsInSameCell:
            case ESM4::FUN_SameFaction:
            case ESM4::FUN_SameRace:
            case ESM4::FUN_SameSex:
            case ESM4::FUN_GetDetected:
            case ESM4::FUN_GetItemCount:
            case ESM4::FUN_GetScriptVariable:
            case ESM4::FUN_GetQuestRunning:
            case ESM4::FUN_GetStage:
            case ESM4::FUN_GetStageDone:
            case ESM4::FUN_GetShouldAttack:
            case ESM4::FUN_GetInCell:
            case ESM4::FUN_GetIsClass:
            case ESM4::FUN_GetIsRace:
            case ESM4::FUN_GetInFaction:
            case ESM4::FUN_GetIsID:
            case ESM4::FUN_GetFactionRank:
            case ESM4::FUN_GetGlobalValue:
            case ESM4::FUN_GetDisposition:
            case ESM4::FUN_GetQuestVariable:
            case ESM4::FUN_GetDeadCount:
            case ESM4::FUN_GetHeadingAngle:
            case ESM4::FUN_GetCrime:
            case ESM4::FUN_GetPCIsClass:
            case ESM4::FUN_GetPCIsRace:
            case ESM4::FUN_GetPCInFaction:
            case ESM4::FUN_GetIsReference:
            case ESM4::FUN_GetIsCurrentWeather:
            case ESM4::FUN_GetIsCurrentPackage:
            case ESM4::FUN_IsCurrentFurnitureRef:
            case ESM4::FUN_IsCurrentFurnitureObj:
            case ESM4::FUN_GetTalkedToPCParam:
            case ESM4::FUN_GetDetectionLevel:
            case ESM4::FUN_GetEquipped:
            case ESM4::FUN_GetPCExpelled:
            case ESM4::FUN_GetPCFactionMurder:
            case ESM4::FUN_GetPCEnemyofFaction:
            case ESM4::FUN_GetPCFactionAttack:
            case ESM4::FUN_IsSpellTarget:
            case ESM4::FUN_GetIsClassDefault:
            case ESM4::FUN_GetIsUsedItem:
            case ESM4::FUN_IsOwner:
            case ESM4::FUN_GetInWorldspace:
                return { 1 };
            default:
                return {};
        }
    }
}

#endif
