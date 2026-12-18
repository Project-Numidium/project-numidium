declare extern type MagicEffectRecord extends Record with
    read Description: string
    read Icon: string
    read NameSetting: string
    read SchoolId: string
    read BaseCost: number
    read Speed: number
    read Flags: number
end
