declare extern type BodyPartRecord extends Record with
    read RaceId: string
    read Part: number
    read Type: number
    read Flags: number
    read IsVampire: boolean
end
