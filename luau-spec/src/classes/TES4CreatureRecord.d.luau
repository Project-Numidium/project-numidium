declare extern type TES4CreatureRecord extends ActorRecord with
    read SpellIds: {string}
    read Factions: {{Id: string, Rank: number}}?
    read Speed: number
    read Strength: number
    read Essential: boolean
    read BaseHealth: number
    read PackageIds: {string}?
    read BaseScale: number
    read Parts: {string}
end
