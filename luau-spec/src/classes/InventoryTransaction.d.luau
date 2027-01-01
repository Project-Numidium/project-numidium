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
    --- SERVER includes source and resulting stack IDs and their parent inventory or cell IDs.
    --- An empty string indicates no corresponding stack or parent, for example on creation or destruction.
    --- SERVER only. Includes automatic unequips in commit order even if the item has been destroyed.
    EquipmentChanges: { { ActorId: string, ItemId: string, RecordId: string, Action: "Equip" | "Unequip" } }?,
    --- Server-approved in-place Use has identical source and destination IDs and preserves the stack.
    Items: { { Record: ItemRecord?, Count: number, Item: Item?, RecordId: string?, ItemId: string?,
        SourceItemId: string?, SourceId: string?, DestinationId: string? } },
}
