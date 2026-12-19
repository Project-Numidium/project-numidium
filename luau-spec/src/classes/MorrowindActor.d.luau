declare extern type MorrowindActor with
    read Stats: MorrowindActorStats
    --- Available on SERVER and for the local CLIENT actor. Keys are lowercase faction IDs.
    read FactionRanks: { [string]: number }?
    read Expelled: { [string]: boolean }?
    read FactionId: string?
    read FactionRank: number?
    read RaceId: string?
    read ClassId: string?
    read BaseDisposition: number
    read ServiceFlags: number
    read OffersTravel: boolean
end
