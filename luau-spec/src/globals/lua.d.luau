-- These names are available directly in an Numidium script's global environment.
type lua = {
    --- The current script's global environment, shared with modules it loads.
    _G: { [string]: any },

    --- The scripting runtime's version string.
    _VERSION: string,

    --- Raises an error if the first argument is false or nil. Otherwise returns all arguments.
    assert: <T, A...>(value: T, A...) -> (T, A...),

    --- Raises an error. The optional level selects the stack frame reported as its source.
    error: (message: any, level: number?) -> never,

    --- Numidium only accepts tables. A protected metatable returns its __metatable value.
    getmetatable: (value: { [any]: any }) -> any,

    --- Iterates consecutive integer keys starting at 1. Honors __ipairs.
    ipairs: <V>(values: { V }) -> (({ V }, number) -> (number?, V), { V }, number),

    --- Returns the next key and value, or nil when iteration finishes.
    next: <K, V>(values: { [K]: V }, key: K?) -> (K?, V?),

    --- Iterates key-value pairs. Honors __pairs.
    pairs: <K, V>(values: { [K]: V }) -> (({ [K]: V }, K?) -> (K?, V), { [K]: V }, nil),

    --- Returns true and the results on success, or false and the error on failure.
    pcall: <A..., R...>(callback: (A...) -> R..., A...) -> (boolean, R...),

    --- Writes the arguments to the Numidium log with the script's name.
    print: (...any) -> (),

    --- Compares two values without invoking __eq.
    rawequal: (first: any, second: any) -> boolean,

    --- Reads a table entry without invoking __index.
    rawget: <K, V>(values: { [K]: V }, key: K) -> V?,

    --- Writes a table entry without invoking __newindex and returns the table.
    rawset: <K, V>(values: { [K]: V }, key: K, value: V?) -> { [K]: V },

    --- Loads a package or module by name and caches its result in the script environment.
    require: (moduleName: string) -> any,

    --- Returns the argument count for "#", or the arguments starting at the given index.
    select: (index: "#" | number, ...any) -> ...any,

    --- Sets or clears a table's metatable and returns the table.
    setmetatable: <T>(value: T, metatable: { [any]: any }?) -> T,

    --- Converts a value to a number.
    --- @param value The value to convert.
    --- @param base The numeric base for a string, from 2 to 36. Defaults to 10.
    --- @return The converted number, or nil if conversion fails.
    tonumber: (value: any, base: number?) -> number?,

    --- Converts a value to a string, honoring __tostring.
    tostring: (value: any) -> string,

    --- Returns the value's basic Lua type name.
    type: (value: any) -> string,

    --- Returns the values in an inclusive index range. The default range is 1 through #values.
    unpack: <V>(values: { V }, first: number?, last: number?) -> ...V,

    --- Like pcall, but passes errors to the supplied handler.
    xpcall: <A..., R...>(callback: (A...) -> R..., handler: (any) -> any, A...) -> (boolean, R...),
}
