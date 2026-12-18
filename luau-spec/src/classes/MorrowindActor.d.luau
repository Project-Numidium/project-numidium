declare extern type MorrowindActor with
    read Stats: MorrowindActorStats
    read FactionId: string?
    read FactionRank: number?
    read RaceId: string?
    read ClassId: string?
    read BaseDisposition: number
    read ServiceFlags: number
    read OffersTravel: boolean
end
