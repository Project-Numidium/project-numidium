--- One successful inventory operation. Stack counts are captured before any subsequent changes.
export type InventoryTransaction = {
    ActorId: string,
    Action: InventoryAction | "Create" | "Destroy",
    --- The originating request, or zero for a server action or another actor.
    Sequence: number,
    Position: Vector3,
    --- True when the stacks entered the actor's inventory.
    Acquired: boolean,
    Items: { { Record: ItemRecord?, Count: number } },
}
