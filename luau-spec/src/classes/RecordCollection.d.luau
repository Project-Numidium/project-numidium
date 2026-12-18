export type RecordCollection<T> = {
    --- Case-insensitive within this collection. Returns nil for missing or deleted records.
    Get: (self: RecordCollection<T>, recordId: string) -> T?,
    --- A read-only snapshot of the effective definitions, including runtime records.
    GetAll: (self: RecordCollection<T>) -> {T},
}
