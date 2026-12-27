export type SoundService = {
    playSound: (id: string) -> boolean,
    --- Play a non-spatial effect from a full VFS path. Returns false if playback could not start.
    PlaySoundFile: (self: SoundService, path: string) -> boolean,
    --- Play a sound record at a fixed world position relative to the camera listener.
    PlaySoundAt: (self: SoundService, id: string, position: Vector3, volume: number?, pitch: number?) -> boolean,
    --- Play locally for the player or follow another actor in 3D. Returns false if playback could not start.
    PlaySoundOn: (self: SoundService, id: string, actor: Actor, volume: number?, pitch: number?) -> boolean,
    --- Actor speech follows the speaker's head. Omit the speaker for non-spatial narration.
    PlayVoice: (path: string, speaker: Actor?) -> (),
    --- Stop a speaker's voice, or the local narration when the speaker is omitted.
    StopVoice: (speaker: Actor?) -> (),
    IsVoiceDone: (speaker: Actor?) -> boolean,
    PlayMusic: (path: string) -> (),
    IsMusicPlaying: () -> boolean,
}
