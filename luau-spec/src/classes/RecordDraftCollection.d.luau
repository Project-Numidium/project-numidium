export type RecordDraftCollection<T, D> = RecordCollection<T> & {
    --- SERVER only. Items other than potions require a template from this collection.
    CreateDraft: ((self: RecordDraftCollection<T, D>, source: T?) -> D)?,
    --- SERVER only. Publish an immutable copy under RecordId or a server-generated ID.
    Create: ((self: RecordDraftCollection<T, D>, draft: D) -> T)?,
}
