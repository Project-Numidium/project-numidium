export type ContentService = {
    --- Stable save identity selected by the trusted game registry. Independent of add-ons.
    GetGameId: () -> string,
    GetFiles: () -> {string},
    HasFile: (name: string) -> boolean,
    --- CLIENT after ContentLoaded. Resolve a cell ID or a Cell.Id without loading the cell.
    GetCellName: (self: ContentService, cellId: string) -> string,
}
