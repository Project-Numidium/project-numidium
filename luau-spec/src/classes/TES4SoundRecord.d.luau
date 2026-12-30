declare extern type TES4SoundRecord extends Record with
    read File: string
    read Volume: number
    read MinDistance: number
    read MaxDistance: number
    read Loop: boolean
    read Spatial: boolean
    read IgnoreEnvironment: boolean
end
