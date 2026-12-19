declare extern type FactionRecord extends Record with
    read Attributes: {string}
    read Skills: {string}
    read Ranks: {string}
    read Reactions: {RecordReaction}
    read Flags: number
    read RankRequirements: {RecordRankRequirement}
end
