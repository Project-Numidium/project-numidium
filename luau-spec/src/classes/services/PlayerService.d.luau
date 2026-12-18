export type PlayerService = {
    --- Available to the admitted CLIENT only.
    LocalPlayer: Player?,
    GetPlayers: (self: PlayerService) -> { Player },
    PlayerAdded: Signal<Player>,
    PlayerRemoved: Signal<Player>,
}
