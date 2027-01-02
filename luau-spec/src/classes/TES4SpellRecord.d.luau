declare extern type TES4SpellRecord extends Record with
    read SpellType: number
    --- Ordered effect codes and icon paths relative to the game's icon directory.
    read Effects: {{Code: string, Icon: string, Flags: number, AssociatedItemId: string}}
end
