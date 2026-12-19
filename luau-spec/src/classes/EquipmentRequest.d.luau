export type EquipmentRequest = {
    Connect: (self: EquipmentRequest, callback: (event: {
        Actor: Actor, Item: Item, ItemId: string, Slot: string, Action: "Equip" | "Unequip",
    }) -> (boolean | "Handled")?) -> Connection,
}
