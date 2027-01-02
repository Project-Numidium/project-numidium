-- Attribute names stay private to the storage adapter. Views and trusted
-- simulation writes use the same descriptors and existing replication scopes.
local Fields = {
    Life = {
        Health = {Key = 'Health', Type = 'number'},
        MaxHealth = {Key = 'MaxHealth', Type = 'number'},
        Magicka = {Key = 'Magicka', Type = 'number'},
        MaxMagicka = {Key = 'MaxMagicka', Type = 'number'},
        Fatigue = {Key = 'Fatigue', Type = 'number'},
        MaxFatigue = {Key = 'MaxFatigue', Type = 'number'},
        IsDead = {Key = 'Dead', Type = 'boolean'},
        IsEssential = {Key = 'Essential', Type = 'boolean'},
        IsKnockedDown = {Key = 'KnockedDown', Type = 'boolean'},
        IsGhost = {Key = 'Ghost', Type = 'boolean'},
        RecoverAt = {Key = 'RecoverAt', Type = 'number'},
    },
    Combat = {
        IsInCombat = {Key = 'InCombat', Type = 'boolean'},
        AttackSequence = {Key = 'AttackSequence', Type = 'number'},
        TargetFormId = {Key = 'CombatTarget', Type = 'number'},
        IgnoresFriendlyHits = {Key = 'IgnoreFriendlyHits', Type = 'boolean'},
    },
    Movement = {
        LoadRatio = {Key = 'Encumbrance', Type = 'number'},
        IsSwimming = {Key = 'Swimming', Type = 'boolean'},
        IsRunning = {Key = 'Running', Type = 'boolean'},
        IsSneaking = {Key = 'Sneaking', Type = 'boolean'},
        IsBlocking = {Key = 'Blocking', Type = 'boolean'},
        Stance = {Key = 'Stance', Type = 'string'},
    },
    AI = {
        IsGuard = {Key = 'Guard', Type = 'boolean'},
        CurrentPackageId = {Key = 'CurrentPackageId', Type = 'string'},
        IsUnconscious = {Key = 'Unconscious', Type = 'boolean'},
        IsAlerted = {Key = 'Alerted', Type = 'boolean'},
        LookTargetFormId = {Key = 'LookTarget', Type = 'number'},
        IdleMotion = {Key = 'IdleMotion', Type = 'string'},
        IdleRequest = {Key = 'IdleRequest', Type = 'number'},
    },
    Attributes = {
        Strength = {Key = 'Strength', Type = 'number'},
        Intelligence = {Key = 'Intelligence', Type = 'number'},
        Willpower = {Key = 'Willpower', Type = 'number'},
        Agility = {Key = 'Agility', Type = 'number'},
        Speed = {Key = 'Speed', Type = 'number'},
        Endurance = {Key = 'Endurance', Type = 'number'},
        Personality = {Key = 'Personality', Type = 'number'},
        Luck = {Key = 'Luck', Type = 'number'},
        Aggression = {Key = 'Aggression', Type = 'number'},
        Level = {Key = 'Level', Type = 'number'},
        Race = {Key = 'Race', Type = 'string'},
        Sex = {Key = 'Sex', Type = 'string'},
        ClassId = {Key = 'ClassId', Type = 'string'},
    },
    Factions = {
        Disposition = {Key = 'Disposition', Type = 'number'},
    },
    Dialogue = {
        SpeakerFormId = {Key = 'DialogueSpeaker', Type = 'number'},
        InfoId = {Key = 'DialogueInfo', Type = 'string'},
        Choices = {Key = 'DialogueChoices', Type = 'string'},
        Heard = {Key = 'DialogueHeard', Type = 'string'},
        Revision = {Key = 'DialogueRevision', Type = 'number'},
    },
    Actor = {
        CharacterName = {Key = 'CharacterName', Type = 'string'},
        IsCreatingCharacter = {Key = 'RaceMenu', Type = 'boolean'},
        ControlsDisabled = {Key = 'PlayerControlsDisabled', Type = 'boolean'},
        LookingDisabled = {Key = 'PlayerLookingDisabled', Type = 'boolean'},
        IsGodMode = {Key = 'GodMode', Type = 'boolean'},
        SelectedSpellId = {Key = 'SelectedSpellId', Type = 'string'},
        EquippedWeaponId = {Key = 'EquippedWeaponId', Type = 'string'},
    },
    Reference = {
        ReferenceId = {Key = 'ReferenceId', Type = 'string'},
        IsDestroyed = {Key = 'Destroyed', Type = 'boolean'},
        IsDisabled = {Key = 'Disabled', Type = 'boolean'},
        OwnerId = {Key = 'OwnerId', Type = 'string'},
        IsScripted = {Key = 'Scripted', Type = 'boolean'},
    },
    Lock = {
        Locked = {Key = 'Locked', Type = 'boolean'},
        LockLevel = {Key = 'LockLevel', Type = 'number'},
    },
    Door = {
        DestinationYaw = {Key = 'DestinationYaw', Type = 'number'},
        KeyId = {Key = 'KeyId', Type = 'string'},
        DestinationX = {Key = 'DestinationX', Type = 'number'},
        DestinationY = {Key = 'DestinationY', Type = 'number'},
        DestinationZ = {Key = 'DestinationZ', Type = 'number'},
    },
    Activator = {
        DefaultAction = {Key = 'DefaultAction', Type = 'string'},
    },
    Item = {
        IsEquipLocked = {Key = 'ItemProperty:TES4.EquipLocked', Type = 'boolean'},
    },
}

function Fields.Read(object, field, getAttribute)
    local value = getAttribute(object, field.Key)
    if field.Type == 'boolean' then
        return value == true
    end
    return if type(value) == field.Type then value else nil
end

function Fields.Write(object, field, value)
    assert(value == nil or type(value) == field.Type, 'Invalid value for ' .. field.Key)
    object:SetAttribute(field.Key, value, field ~= Fields.AI.CurrentPackageId)
end

return table.freeze(Fields)
