--- CLIENT world presentation. Includes only actors with a loaded model.
export type AnimationService = {
    --- Text keys in seconds relative to the beginning of the placed model's named clip.
    GetSequenceEvents: (self: AnimationService, targetId: string, sequence: string) -> {{Time: number, Text: string}}?,
    --- Replica scenes only. Pass just the actor to release its local gaze and speech pose.
    SetFacePose: (self: AnimationService, actor: Object, target: Vector3?, lipPath: string?, seconds: number?, expression: string?, strength: number?) -> (),
    --- Combine individual body regions with bit32.bor. UpperBody includes the torso and both arms.
    BlendMask: { LowerBody: number, Torso: number, LeftArm: number, RightArm: number, UpperBody: number, All: number },
    GetAnimators: (self: AnimationService) -> { Animator },
}
