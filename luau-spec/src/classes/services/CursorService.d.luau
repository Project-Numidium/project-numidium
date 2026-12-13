export type CursorService = {
    DefaultCursor: Cursor?,
    RegisterCursor: (self: CursorService, options: CursorOptions) -> Cursor,
}
