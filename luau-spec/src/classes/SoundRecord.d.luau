declare extern type SoundRecord extends Record with
    read File: string
    read Volume: number
    read MinRange: number
    read MaxRange: number
end
