--- Source snapshot. Travel may have unloaded the target before the listener runs.
export type ActivationEvent = {
    TargetId: string,
    TargetType: string,
    ActorId: string?,
    Action: "Open" | "Close" | "Travel" | "Interact" | "Handled",
    Position: Vector3,
    Record: WorldObjectRecord?,
}
