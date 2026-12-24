--- One successful inventory operation. Stack counts are captured before any subsequent changes.
export type InventoryTransaction = {
    ActorId: string,
    Action: InventoryAction | "Create" | "Destroy",
    --- The originating request, or zero for a server action or another actor.
    Sequence: number,
    Position: Vector3,
    --- True when the stacks entered the actor's inventory.
    Acquired: boolean,
    --- Item is the local actor's resulting stack for a take or pickup, if it still exists.
    --- Count is the quantity moved, even when Item already contained other units.
    Items: { { Record: ItemRecord?, Count: number, Item: Item? } },
}
