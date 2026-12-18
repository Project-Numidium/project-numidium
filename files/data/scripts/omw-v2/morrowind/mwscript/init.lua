local service, registerCharacter, registerWorld, registerQueries, registerCrime, simulation, clock, crime, registerDialogue, Vector3 = ...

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

registerCharacter(service)
registerWorld(service, simulation, clock, Vector3)
registerQueries(service)
registerCrime(service, crime)
registerDialogue(service)
