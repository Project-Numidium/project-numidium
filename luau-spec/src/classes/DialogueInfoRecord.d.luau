declare extern type DialogueInfoRecord extends Record with
    read TopicId: string
    read Response: string
    read Sound: string
    read ActorId: string
    read PreviousId: string
    read NextId: string
    read RaceId: string
    read ClassId: string
    read FactionId: string
    read FactionLess: boolean
    read PlayerFactionId: string
    read Cell: string
    read JournalIndex: number
    read QuestStatus: number
    read Disposition: number
    read Rank: number
    read Gender: number
    read PlayerRank: number
    read ResultScript: string
    read Conditions: {DialogueCondition}
end
