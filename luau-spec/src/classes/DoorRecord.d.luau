declare extern type DoorRecord extends WorldObjectRecord with
    read OpenSoundId: string
    read CloseSoundId: string
end
