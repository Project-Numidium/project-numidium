declare extern type NPCRecord extends ActorRecord with
    read RaceId: string
    read ClassId: string
    read FactionId: string
    read HeadId: string
    read HairId: string
    read IsFemale: boolean
    read Reputation: number
end
