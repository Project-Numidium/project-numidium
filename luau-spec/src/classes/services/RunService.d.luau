export type RunService = {
    --- Menu, player UI and multiplayer clients. Receives frame duration in seconds. Absent on the server.
    PreRender: Signal<number>,
    --- Multiplayer server only. Receives the simulation step in seconds after the tick commits.
    Heartbeat: Signal<number>?,
}
