--- A live actor with Morrowind stats. The original actor.Morrowind data view remains available.
declare extern type MorrowindActor extends Actor with
    read Stats: MorrowindActorStats
    --- Available on SERVER and for the local CLIENT actor. Keys are lowercase faction IDs.
    read FactionRanks: { [string]: number }?
    read Expelled: { [string]: boolean }?
    read ActiveEffects: { { Id: string, Stat: string, Power: number, Remaining: number, Source: string? } }?
    read PowerUses: { [string]: number }?
    read CustomClass: MorrowindCustomClass?
    read BirthSignId: string?
    read Reputation: number?
    read Bounty: number?
    --- Skill increases since the last level, by governing attribute. Owner and SERVER only.
    read SkillIncreases: { [string]: number }?
    read FactionId: string?
    read FactionRank: number?
    read RaceId: string?
    read ClassId: string?
    read BaseDisposition: number
    read ServiceFlags: number
    read OffersTravel: boolean
    read Equipment: MorrowindEquipment?
end
