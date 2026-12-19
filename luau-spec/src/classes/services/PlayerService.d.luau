export type PlayerService = {
    --- Available to the admitted CLIENT only.
    LocalPlayer: Player?,
    GetPlayers: (self: PlayerService) -> { Player },
    --- SERVER. Fires once on death with the player, their actor and the responsible actor, if known.
    CharacterDied: Signal<Player, Actor, Actor?>?,
    PlayerAdded: Signal<Player>,
    PlayerRemoved: Signal<Player>,
}
