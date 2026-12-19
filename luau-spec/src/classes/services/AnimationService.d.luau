--- CLIENT world presentation. Includes only actors with a loaded model.
export type AnimationService = {
    --- Combine individual body regions with bit32.bor. UpperBody includes the torso and both arms.
    BlendMask: { LowerBody: number, Torso: number, LeftArm: number, RightArm: number, UpperBody: number, All: number },
    GetAnimators: (self: AnimationService) -> { Animator },
}
