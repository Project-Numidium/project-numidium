export type WorldSnapshot = {
    GameId: string,
    Files: { string }?,
    WorldId: string, CharacterId: string, Id: string?, Kind: string, Description: string?,
    TimestampText: string?, HasScreenshot: boolean,
    Metadata: { PlayerName: string, ClassName: string, Level: number, CellId: string, CellName: string, TimePlayed: number,
        MaximumHealth: number?, Health: number? },
}
