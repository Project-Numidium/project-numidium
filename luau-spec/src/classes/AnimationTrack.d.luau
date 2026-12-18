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
    Priority: number
    BlendMask: number
    HoldLastFrame: boolean
    StartKey: string
    StopKey: string
    --- Start at a normalized position between zero and one.
    function Play(self, progress: number?): ()
    function Stop(self): ()
end
