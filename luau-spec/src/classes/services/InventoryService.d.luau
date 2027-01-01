--- Built-in fields and extensions registered with ItemService.
export type ItemState = { Condition: number?, Charge: number?, Soul: string?, [string]: ItemProperty? }

export type InventoryService = {
    --- SERVER only. Create a stack with instance properties before publishing it.
    CreateItem: ((self: InventoryService, actor: Actor | Container, recordId: string, count: number, properties: ItemState?) -> Item?)?,
    --- SERVER only. Change an entire inventory stack and advance both revisions.
    SetItemState: ((self: InventoryService, item: Item, properties: ItemState) -> ())?,
    --- Maximum distance from the top centre of the actor to a world item or placement surface, including active reach bonuses.
    --- Visibility and inventory permissions are checked separately on the server.
    GetItemReach: (self: InventoryService, actor: Actor) -> number,
    --- SERVER only. Populate a lazy inventory once without opening it for a player.
    Resolve: ((self: InventoryService, inventory: Inventory, level: number?) -> ())?,
    --- SERVER only. Fired for each acquired stack after the entire transaction succeeds.
    ItemTaken: Signal<{ Actor: Actor, Item: Item, Source: WorldObject?, Count: number, Owner: string,
        Faction: string, OwnerRank: number?, OwnerGlobal: string? }>?,
    --- SERVER only. Called after validation, before an equip, unequip or full drop of equipped gear.
    --- Return false to deny or "Handled" to finish without changing equipment. Errors veto the request.
    EquipmentRequested: EquipmentRequest?,
    --- SERVER only. Fires after slot changes, including forced removal, breakage and consumption.
    --- Item is nil if the stack no longer exists. ItemId always identifies the original stack.
    EquipmentChanged: Signal<{ Actor: Actor, Item: Item?, ItemId: string, Slot: string, Action: "Equip" | "Unequip" }>?,
    --- SERVER only. Move stacks atomically, bypassing ordinary access rules. Omit Recipient to remove items.
    TransferItems: ((self: InventoryService, actor: Actor | Container,
        transfers: { { Item: Item, Recipient: Inventory?, Count: number } }) -> boolean)?,

    --- CLIENT only. Returns a sequence for Resolved. Opening targets a holder, TakeAll targets an inventory.
    --- Pickup accepts a world hit point for reach validation. In Morrowind, pass the actor's inventory
    --- as destination to take the stack directly, including books. Omit it for ordinary activation.
    --- Drop accepts a proposed world surface point. Omit it to drop at the actor's feet. Supply the slot for equipped items.
    Request: ((self: InventoryService, action: InventoryAction, target: Object?, count: number?, destination: Object?, slot: string?, point: Vector3?) -> number?)?,
    Resolved: Signal<InventoryResult>?,
    --- SERVER receives committed inventory operations with private stack and holder IDs.
    --- CLIENT receives local changes and visible world pickups and drops by other actors.
    --- Delivered before the corresponding Resolved event. A read prompt only commits on Take.
    TransactionCommitted: Signal<InventoryTransaction>?,
    --- The subset of transactions that added items, including scripted Create grants.
    ItemsAcquired: Signal<InventoryTransaction>?,
    --- CLIENT only. Fires when another inventory becomes accessible. Check IsValid and IsResolved while viewing it.
    Opened: Signal<Inventory>?,
    --- Multiplayer SERVER only. Fires once after consuming one item. Single-player uses native effects.
    ItemConsumed: Signal<{ Actor: Actor, Record: ItemRecord }>?,
    --- SERVER only. Create takes a record ID. Other actions take live objects.
    Execute: ((self: InventoryService, actor: Actor, action: InventoryAction | "Create" | "Destroy", target: (Object | string)?, count: number?, destination: Object?, slot: string?, point: Vector3?) -> boolean)?,
    --- SERVER only. Returning false or raising an error rejects the action.
    RegisterHandler: ((self: InventoryService, handler: (Actor, string, Object, Object?, string, number, Vector3?) -> boolean?) -> ())?,
}
