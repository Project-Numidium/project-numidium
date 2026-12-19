--- SERVER only, available through Numidium.Morrowind.Crime.
export type MorrowindCrime = {
    IsTheft: (actor: Actor, item: Item, holder: WorldObject?) -> boolean,
    GetStolenCount: (actor: Actor, recordId: string, owner: string?, faction: boolean?) -> number,
    IsExpelled: (actor: Actor, faction: string) -> boolean,
    GetFactionRank: (actor: Actor, faction: string) -> number?,
    SetFactionRank: (actor: Actor, faction: string, rank: number?) -> (),
}
