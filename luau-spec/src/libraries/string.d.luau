--- Byte-oriented string operations, Lua patterns and binary formats.
declare string: {
    --- Returns the byte values in an inclusive range, defaulting to the first byte.
    byte: (text: string, first: number?, last: number?) -> ...number,

    --- Builds a string from byte values.
    char: (...number) -> string,

    --- Returns the start and end positions and any captures. Set plain to search literally.
    find: (text: string, pattern: string, start: number?, plain: boolean?) -> (number?, number?, ...any),

    --- Formats arguments according to the format string.
    format: (format: string, ...any) -> string,

    --- Iterates over successive matches, returning captures or the entire match.
    gmatch: (text: string, pattern: string) -> (() -> ...any),

    --- Returns the replaced string and match count. The optional limit caps replacements.
    gsub: (text: string, pattern: string, replacement: string | number | { [any]: any } | ((...any) -> any), limit: number?) -> (string, number),

    --- Returns the length in bytes.
    len: (text: string) -> number,

    --- Converts uppercase ASCII letters to lowercase.
    lower: (text: string) -> string,

    --- Returns the first match's captures, the full match if there are no captures, or nil.
    match: (text: string, pattern: string, start: number?) -> ...any,

    --- Encodes values in a binary string according to the format.
    pack: (format: string, ...any) -> string,

    --- Returns the number of bytes required by a fixed-size binary format.
    packsize: (format: string) -> number,

    --- Repeats the string the specified number of times.
    rep: (text: string, count: number) -> string,

    --- Reverses the order of bytes.
    reverse: (text: string) -> string,

    --- Splits on a literal separator, defaulting to a comma. An empty separator splits into bytes.
    split: (text: string, separator: string?) -> { string },

    --- Extracts an inclusive byte range. Negative indices count from the end.
    sub: (text: string, first: number, last: number?) -> string,

    --- Decodes binary values and returns the next byte position after them.
    unpack: (format: string, data: string, position: number?) -> ...any,

    --- Converts lowercase ASCII letters to uppercase.
    upper: (text: string) -> string,
}
