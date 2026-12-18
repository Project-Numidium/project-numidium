--- CLIENT world presentation. Includes only actors with a loaded model.
export type AnimationService = {
    BlendMask: { LowerBody: number, UpperBody: number, All: number },
    GetAnimators: (self: AnimationService) -> { Animator },
}
