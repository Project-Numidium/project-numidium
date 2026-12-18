declare extern type LightRecord extends ItemRecord with
    read Time: number
    read Radius: number
    read Color: number
    read SoundId: string
    read Flags: number
    read IsCarryable: boolean
end
