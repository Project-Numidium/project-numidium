export type RecordService = {
    --- Looks up effective content without loading a cell. World objects take priority.
    --- Use the game collection to disambiguate other duplicate IDs.
    GetRecord: (self: RecordService, recordId: string) -> Record?,
    --- Find a content record within a four-character collection by case-insensitive editor ID.
    GetAll: (self: RecordService, collection: string) -> {Record},
    GetByEditorId: (self: RecordService, collection: string, editorId: string) -> Record?,
    --- SERVER only. Clone a carryable item under a new world-local ID.
    CreateRecord: ((self: RecordService, recordId: string, source: ItemRecord, fields: ItemRecordOverrides) -> ItemRecord)?,
    --- SERVER only. Update a CreateRecord clone and its existing stacks. Collection drafts publish immutable records.
    UpdateRecord: ((self: RecordService, record: ItemRecord, fields: ItemRecordOverrides) -> ())?,
}
