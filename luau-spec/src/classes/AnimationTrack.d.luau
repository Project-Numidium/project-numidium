--- Visual playback only. Configure priority, mask and key range while stopped.
declare extern type AnimationTrack with
    read Name: string
    read IsPlaying: boolean
    read Progress: number
    read Length: number
    read Velocity: number
    read KeyReached: Signal<string>
    read Stopped: Signal<string>
    Speed: number
    Looped: boolean
    --- Extra repeats before the final section of a looped clip. Nil repeats indefinitely.
    LoopCount: number?
    --- The playback layer. Setting it resets all per-mask priorities.
    Priority: number
    BlendMask: number
    HoldLastFrame: boolean
    StartKey: string
    StopKey: string
    --- Override priority for selected body groups without moving the track to a different layer.
    function SetBlendPriority(self, mask: number, priority: number): ()
    --- Time of a text key in seconds relative to StartKey. Nil if either key is missing.
    function GetKeyTime(self, key: string): number?
    --- Start at a normalized position between zero and one.
    function Play(self, progress: number?): ()
    function Stop(self): ()
end
