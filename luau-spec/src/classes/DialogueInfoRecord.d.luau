declare extern type DialogueInfoRecord extends Record with
    read ResponseFlags: number?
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
    --- Localized response fragments in playback order for multi-response records.
    read Responses: {string}?
    --- TES4 voice file suffixes in response order.
    read ResponseEmotions: {number}?
    read ResponseIntensities: {number}?
    read ResponseNumbers: {number}?
    --- Outgoing TES4 topic links (TCLT), in authored order.
    read ChoiceTopicIds: {string}?
    --- Incoming TES4 topic links (TCLF) restricting which topics may precede this response.
    read PreviousTopicIds: {string}?
    read QuestId: string?
    read Programs: {{Bytecode: string, Stage: number, Entry: number, Offset: number, Count: number?}}?
    read Operands: {{Id: string?, Form: number?, Variable: number?}}?
    read TES4Conditions: {TES4Condition}?
end
