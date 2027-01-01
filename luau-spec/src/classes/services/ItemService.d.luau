export type ItemProperty = boolean | number | string

--- Registered extensions are persisted and replicated with the stack. Different values prevent merging.
export type ItemService = {
    --- SERVER only. Register once per session before setting values. RecordId requires an existing record.
    RegisterProperty: ((self: ItemService, name: string, kind: "Boolean" | "Number" | "String" | "RecordId") -> ())?,
    --- SERVER only. Set a registered property on the whole inventory stack. Nil clears it.
    SetProperty: ((self: ItemService, item: Item, name: string, value: ItemProperty?) -> ())?,
    --- Read a registered extension on a visible stack. Unset values return nil.
    GetProperty: (self: ItemService, item: Item, name: string) -> ItemProperty?,
}
