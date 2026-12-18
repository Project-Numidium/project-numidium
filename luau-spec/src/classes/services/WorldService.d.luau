--- The server world or the current client snapshot.
export type WorldService = {
    GetObjectById: (self: WorldService, id: string) -> Object?,
    GetCells: (self: WorldService) -> { Cell },
    GetCell: (self: WorldService, nameOrId: string) -> Cell?,
    ObjectAdded: Signal<Object>,
    ObjectRemoved: Signal<Object>,
}
