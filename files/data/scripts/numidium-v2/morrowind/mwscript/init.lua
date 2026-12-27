local service, registerCharacter, registerWorld, registerQueries, registerCrime, simulation, clock, crime, registerDialogue, Vector3, inventory, dialogueBridge, registerMap, WeatherService, rest, CombatService = ...

service:SetGlobalScope('CharGenState', 'Character')
service:SetGlobalScope('PCRace', 'Character')
for _, name in ipairs({'main', 'CharGen', 'VampireCheck', 'RaceCheck', 'CharGenDialogueMessage', 'CharGenJournalMessage'}) do
    service:SetScriptScope(name, 'Character')
end

for _, name in ipairs({'CharGenNameNPC', 'CharGenWalkNPC', 'CharGenRaceNPC', 'CharGenClassNPC',
    'CharGenStatsSheet', 'CharGenCustomsDoor', 'CharGenBed', 'CharGenBoatNPC', 'CharGenBoatWomen',
    'CharGenDoorEnterCaptain', 'CharGenDoorExit', 'CharGenDoorExitCaptain', 'CharGenDoorGuardTalker',
    'CharGenDagger', 'CharGenDisable', 'CharGenFatigueBarrel', 'CharGenStuffRoom', 'CharGen_Ring_Keley'}) do
    service:SetScriptScope(name, 'CharacterObject')
end

-- The original script still runs on its normal tick and owns the lifetime of OnPCEquip.
local function OnEquipmentRequested(request)
    if request.Actor.ClassName ~= 'Actor' or request.Action ~= "Equip" or request.Item.Script == "" then
        return
    end

    if service:GetObjectLocal(request.Actor, request.Item, "PCSkipEquip") == 1 then
        service:SetObjectLocal(request.Actor, request.Item, "OnPCEquip", 1)
        return "Handled"
    end
end

local function OnEquipmentChanged(change)
    if change.Actor.ClassName == 'Actor' and change.Item and change.Item.Script ~= "" then
        local equipped = if change.Action == "Equip" then 1 else 0

        service:SetObjectLocal(change.Actor, change.Item, "OnPCEquip", equipped)
    end
end

inventory.EquipmentRequested:Connect(OnEquipmentRequested)
inventory.EquipmentChanged:Connect(OnEquipmentChanged)

registerCharacter(service, rest)
registerWorld(service, simulation, Vector3, WeatherService, CombatService, clock)
registerQueries(service)
registerCrime(service, crime)
registerMap(service)
return registerDialogue(service, dialogueBridge)
