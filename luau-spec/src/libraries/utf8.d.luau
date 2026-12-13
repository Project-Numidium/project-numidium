--- Work with UTF-8 code points and one-based byte positions.
declare utf8: {
    --- A Lua pattern matching a single UTF-8 character in a valid string.
    charpattern: string,

    --- Encodes the supplied code points as a UTF-8 string.
    char: (...number) -> string,

    --- Decodes code points starting in the inclusive byte range. The last position defaults to the first.
    codepoint: (text: string, first: number?, last: number?) -> ...number,

    --- Returns an iterator over byte positions and code points.
    codes: (text: string) -> (() -> (number?, number?)),

    --- Counts code points in a byte range. Invalid input returns nil and the offending byte position.
    len: (text: string, first: number?, last: number?) -> (number?, number?),

    --- Finds the starting byte of the nth character relative to a position. Zero selects the containing character.
    offset: (text: string, n: number, position: number?) -> number?,
}
