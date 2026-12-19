--- Ownership information on a placed reference or item stack.
export type MorrowindReference = {
    OwnerRank: number?,
    OwnerGlobal: string?,
    --- The local player's value of the controlling global, when present.
    OwnerGlobalValue: number?,
    --- CLIENT theft counts for this record, keyed by Owner:id or Faction:id.
    StolenFrom: { [string]: number },
}
