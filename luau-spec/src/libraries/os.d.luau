--- System dates and timestamps in seconds since the Unix epoch.
declare os: {
    --- Formats a timestamp, defaulting to now. Prefix the format with ! for UTC. *t returns calendar fields.
    date: ((format: "*t" | "!*t", timestamp: number?) -> {
        year: number,
        month: number,
        day: number,
        hour: number,
        min: number,
        sec: number,
        wday: number,
        yday: number,
        isdst: boolean,
    }?) & ((format: string?, timestamp: number?) -> string?),

    --- Subtracts the second timestamp from the first. The second defaults to zero.
    difftime: (first: number, second: number?) -> number,

    --- Returns the current timestamp or converts a UTC date to seconds. The time defaults to noon.
    time: (() -> number) & ((date: {
        year: number,
        month: number,
        day: number,
        hour: number?,
        min: number?,
        sec: number?,
        isdst: boolean?,
    }) -> number?),
}
