export type RunService = {
    --- Admitted world UI only. False for both hosts and guests.
    IsPrivate: boolean?,
    --- Available from application startup, including before network admission.
    Role: "Server" | "Client",
    --- Application CLIENT only. Content records, localization and sounds are ready.
    ContentLoaded: Signal<>?,
    --- Application CLIENT only. Query again on GameStateChanged.
    GetGameState: ((self: RunService) -> ("NoGame" | "Running" | "Ended"))?,
    GameStateChanged: Signal<>?,
    --- Private world CLIENT only. End play and notify the application after the death animation.
    FinishPlayerDeath: ((self: RunService) -> ())?,
    --- Application CLIENT. Fires after the local player's death animation finishes.
    PlayerDeathAnimationFinished: Signal<>?,
    --- Application CLIENT only. Menus, rendering, camera and session services are ready.
    EngineReady: Signal<>?,
    --- Application CLIENT only. Fires after the player's world UI starts.
    WorldEntered: Signal<>?,
    --- Application CLIENT only. Fires after the player's world UI stops.
    WorldLeft: Signal<>?,
    --- Fires once when this script scope ends, including on session disconnect.
    Stopping: Signal<>,
    --- CLIENT only. Receives frame duration in seconds. Absent on SERVER.
    PreRender: Signal<number>?,
    --- SERVER only. Receives the simulation step in seconds after the tick commits.
    --- Private worlds skip this event while the simulation is paused.
    Heartbeat: Signal<number>?,
}
