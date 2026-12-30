declare extern type WorldObjectRecord extends Record with
    read SoundId: string?
    read OpenSoundId: string?
    read CloseSoundId: string?
    read ScriptId: string?
end
