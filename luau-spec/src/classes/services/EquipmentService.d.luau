--- SERVER only. InventoryService.Request remains the client request path.
export type EquipmentService = {
    --- The active game may supply a single pure resolver for additional occupied slots.
    --- The primary slot is always included. Coverage is recomputed from the equipped instance.
    SetCoverageResolver: (self: EquipmentService, resolve: (item: Item, primary: string) -> {string}) -> (),
    GetOccupant: (self: EquipmentService, actor: Actor, slot: string) -> Item?,
    --- Conflicting removals and the new assignment are authorized and committed together.
    Equip: (self: EquipmentService, actor: Actor, item: Item, primary: string) -> boolean,
    Unequip: (self: EquipmentService, actor: Actor, item: Item) -> boolean,
    Requested: EquipmentRequest,
    Changed: Signal<{ Actor: Actor, Item: Item?, ItemId: string, Slot: string, Action: "Equip" | "Unequip" }>,
}
