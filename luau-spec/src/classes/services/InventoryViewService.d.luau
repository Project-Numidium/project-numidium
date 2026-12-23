--- Presentation bridge for the bundled world UI.
export type InventoryViewService = {
    Enable: (self: InventoryViewService) -> (),
    GetMode: (self: InventoryViewService) -> ("Inventory" | "Blocked" | "Requested" | "None" | "Disabled"),
    Close: (self: InventoryViewService) -> (),
    --- Available independently of whether the player has closed the panel.
    IsAllowed: (self: InventoryViewService, window: string) -> boolean,
    IsForcedHidden: (self: InventoryViewService, window: string) -> boolean,
    --- Toggle a panel while the inventory is open.
    ToggleVisible: (self: InventoryViewService, window: string) -> (),
    IsVisible: (self: InventoryViewService, window: string) -> boolean,
    ToggleMaximized: (self: InventoryViewService, window: string) -> (),
    IsPinned: (self: InventoryViewService, window: string?) -> boolean,
    SetPinned: (self: InventoryViewService, pinned: boolean, window: string?) -> (),
    --- Position and size as fractions of the viewport, in x, y, width, height order.
    GetWindowBounds: (self: InventoryViewService, window: "Inventory" | "InventoryContainer" | "Container" | "Stats" | "Magic" | "Map" | "Dialogue") -> (number, number, number, number),
    SetWindowBounds: (self: InventoryViewService, window: "Inventory" | "InventoryContainer" | "Container" | "Stats" | "Magic" | "Map" | "Dialogue", x: number, y: number, width: number, height: number) -> (),
    GetArmorRating: (self: InventoryViewService) -> number,
    ResolveIcon: (self: InventoryViewService, icon: string) -> string,
}
