export type CursorOptions = {
    Name: string?,
    Source: string,
    Size: { X: number, Y: number },
    Hotspot: { X: number, Y: number },
    Rotation: number?,
}

export type CursorService = {
    DefaultCursor: Cursor?,
    RegisterCursor: (self: CursorService, options: CursorOptions) -> Cursor,
}
