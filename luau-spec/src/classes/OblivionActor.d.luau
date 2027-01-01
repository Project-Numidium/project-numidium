--- Live Oblivion NPC, creature or player. Check object:IsA("OblivionActor") and cast with :: OblivionActor.
--- Components follow the live handle. Cache a component for repeated reads and discard it when IsValid is false.
--- Mutating methods marked SERVER are absent on clients. Optional values depend on replication and initialization.
declare extern type OblivionActor extends Actor with
    read ReferenceId: string?
    read IsDestroyed: boolean
    read IsDisabled: boolean
    read OwnerId: string?
    read IsScripted: boolean
    read CharacterName: string?
    read IsCreatingCharacter: boolean
    read ControlsDisabled: boolean
    read LookingDisabled: boolean
    read IsGodMode: boolean
    read SelectedSpellId: string?
    read EquippedWeaponId: string?
    read Life: OblivionActorLife
    read Attributes: OblivionActorAttributes
    read Skills: OblivionActorSkills
    read AI: OblivionActorAI
    read Combat: OblivionActorCombat
    read Movement: OblivionActorMovement
    read Factions: OblivionActorFactions
    read Dialogue: OblivionActorDialogue
    read Equipment: OblivionEquipment?
end
