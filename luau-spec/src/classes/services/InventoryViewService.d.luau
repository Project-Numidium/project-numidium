--- Presentation bridge for the bundled world UI.
export type InventoryViewService = {
    Enable: (self: InventoryViewService) -> (),
    GetMode: (self: InventoryViewService) -> ("Inventory" | "Blocked" | "Requested" | "None" | "Disabled"),
    Close: (self: InventoryViewService) -> (),
    IsPinned: (self: InventoryViewService) -> boolean,
    SetPinned: (self: InventoryViewService, pinned: boolean) -> (),
    --- Position and size as fractions of the viewport, in x, y, width, height order.
    GetWindowBounds: (self: InventoryViewService, window: "Inventory" | "InventoryContainer" | "Container") -> (number, number, number, number),
    SetWindowBounds: (self: InventoryViewService, window: "Inventory" | "InventoryContainer" | "Container", x: number, y: number, width: number, height: number) -> (),
    GetArmorRating: (self: InventoryViewService) -> number,
    --- Adds a location label to the world map without exploring the terrain.
    AddMapMarker: (self: InventoryViewService, name: string, gridX: number, gridY: number) -> (),
    ResolveIcon: (self: InventoryViewService, icon: string) -> string,
}
