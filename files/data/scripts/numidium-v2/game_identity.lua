-- Trusted by the client and the standalone server, including before a world exists.
-- Keep IDs stable across releases. Aliases for the same game can share an ID.
return table.freeze({
    ['morrowind.esm'] = 'morrowind',
    ['oblivion.esm'] = 'oblivion',
})
