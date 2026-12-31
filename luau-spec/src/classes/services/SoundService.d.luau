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
    --- Start spatial voice audio, replacing only the specified channel.
    PlaySpeech: (self: SoundService, channel: string, path: string, position: Vector3, minDistance: number, maxDistance: number) -> boolean,
    --- Move a voice and return its playback time in seconds, or nil after playback.
    UpdateSpeech: (self: SoundService, channel: string, position: Vector3) -> number?,
    StopSpeech: (self: SoundService, channel: string) -> (),
    PlayMusic: (path: string) -> (),
    IsMusicPlaying: () -> boolean,
}
