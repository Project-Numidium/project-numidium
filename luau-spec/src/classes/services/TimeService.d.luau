--- World clock access is available in network worlds. Only SERVER can change policy.
export type TimeService = {
    --- SERVER only. Advances calendar time if all time passage handlers approve.
    PassTime: ((self: TimeService, source: string, hours: number) -> boolean)?,

    --- SERVER. Fired after an approved calendar jump, in game hours.
    TimePassed: Signal<(string, number)>?,
    --- SERVER. Wall seconds processed while private gameplay and simulation timers are paused.
    PausedStep: Signal<number>?,
    OnTimePassageRequested: TimeRequest?,
    OnRestRequested: TimeRequest?,
    --- CLIENT only. Keep the handle until Release. Hosted and joined worlds return nil.
    Pause: ((self: TimeService) -> SimulationPause?)?,
    GetTime: ((self: TimeService) -> GameTime)?,
    SetTimeScale: ((self: TimeService, scale: number) -> ())?,
    SetPauseWhenEmpty: ((self: TimeService, pause: boolean) -> ())?,
    --- Runs once after the given number of simulation seconds. Returns a cancellation function.
    Delay: ((self: TimeService, seconds: number, callback: () -> ()) -> (() -> ()))?,
}
