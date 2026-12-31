declare extern type TES4SkillRecord extends Record with
    read SkillIndex: number
    --- Stable skill key shared with NPC and race records.
    read SkillName: string?
    read ActorValue: number
    read GoverningAttribute: number
    read Specialization: number
    read UseValue1: number
    read UseValue2: number
    read Icon: string?
    read Description: string?
    read ApprenticeMessage: string?
    read JourneymanMessage: string?
    read ExpertMessage: string?
    read MasterMessage: string?
end
