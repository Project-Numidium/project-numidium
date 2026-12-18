--- Create, inspect and modify arrays and dictionaries.
declare table: {
    --- Removes all entries while keeping the allocated capacity.
    clear: (values: {}) -> (),

    --- Returns a shallow, mutable copy with the same metatable.
    clone: <T>(values: T) -> T,

    --- Joins array elements in the inclusive range using the supplied separator.
    concat: (values: { read [number]: string | number }, separator: string?, first: number?, last: number?) -> string,

    --- Allocates an array with room for count elements and an optional initial value.
    create: <V>(count: number, value: V?) -> { V },

    --- Returns the first index containing the value, or nil if absent.
    find: <V>(values: { V }, value: V, start: number?) -> number?,

    --- Calls the callback for each key and value until it returns a non-nil result.
    foreach: <K, V>(values: { [K]: V }, callback: (K, V) -> any) -> any,

    --- Calls the callback in array order until it returns a non-nil result.
    foreachi: <V>(values: { V }, callback: (number, V) -> any) -> any,

    --- Makes the table read-only and returns it. Nested tables remain unchanged.
    freeze: <T>(values: T) -> T,

    --- Returns the array length, equivalent to #values.
    getn: <V>(values: { V }) -> number,

    --- Appends a value or inserts it at a position, shifting later elements right.
    --- @param values The array to modify.
    --- @param position The index at which to insert the value.
    --- @param value The element to insert.
    insert: (<V>(values: { V }, value: V) -> ())
        & (<V>(values: { V }, position: number, value: V) -> ()),

    --- Returns whether the table is read-only.
    isfrozen: (values: {}) -> boolean,

    --- Returns the largest positive numeric key, or zero if there are none.
    maxn: (values: {}) -> number,

    --- Copies an inclusive range and returns the destination, which defaults to the source.
    move: <V>(source: { V }, first: number, last: number, target: number, destination: { V }?) -> { V },

    --- Collects arguments into an array. The n field counts all arguments, including nils.
    pack: <V>(...V) -> { n: number, [number]: V },

    --- Removes and returns an element, defaulting to the last one.
    remove: <V>(values: { V }, position: number?) -> V?,

    --- Sorts the array in place. The comparison returns true when its first argument comes first.
    sort: <V>(values: { V }, compare: ((V, V) -> boolean)?) -> (),

    --- Returns the elements in an inclusive range as separate values.
    unpack: <V>(values: { V }, first: number?, last: number?) -> ...V,
}
