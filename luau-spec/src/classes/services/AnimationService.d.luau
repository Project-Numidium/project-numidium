--- CLIENT presentation and SERVER keyframe sampling. Check role-specific methods before use.
export type AnimationService = {
    --- SERVER. Play a placed activator's named NIF sequence once. Returns false for missing or busy targets.
    --- Restart replaces a running named sequence. The final pose persists until another sequence plays.
    PlaySequence: ((self: AnimationService, target: Activator, name: string, restart: boolean?) -> boolean)?,
    --- SERVER. Let eligible keyframed parts fall under gravity after the named clip finishes.
    SetReleaseAfterSequence: ((self: AnimationService, target: Activator, release: boolean) -> ())?,
    --- Text keys in seconds relative to the beginning of the placed model's named clip.
    GetSequenceEvents: ((self: AnimationService, targetId: string, sequence: string) -> {{Time: number, Text: string}}?)?,
    --- Replica scenes only. Pass just the actor to release its local gaze and speech pose.
    SetFacePose: ((self: AnimationService, actor: Object, target: Vector3?, lipPath: string?, seconds: number?, expression: string?, strength: number?) -> ())?,
    --- Combine individual body regions with bit32.bor. UpperBody includes the torso and both arms.
    BlendMask: ({ LowerBody: number, Torso: number, LeftArm: number, RightArm: number, UpperBody: number, All: number })?,
    GetAnimators: ((self: AnimationService) -> { Animator })?,
    --- SERVER only.
    AnimationMarker: (Signal<string>)?,
    --- SERVER. Lowercase marker names and absolute times in seconds from a VFS keyframe file.
    GetAnimationKeys: ((self: AnimationService, path: string, group: string) -> {[string]: number})?,
    GetAnimationEvents: ((self: AnimationService, path: string, startTime: number, endTime: number) -> {{Time: number, Text: string}})?,
    -- Horizontal speed of a bone in model units per second.
    GetAnimationVelocity: ((self: AnimationService, path: string, bone: string, startTime: number, endTime: number) -> number)?,
    --- Sample a bone or attached model socket in model space at an absolute clip time.
    SampleAttachment: ((self: AnimationService, path: string, time: number, model: string, bone: string, part: string?, socket: string?, partTime: number?) -> Vector3?)?,
}
