declare extern type Weapon extends Item with
    read Record: (WeaponRecord | TES4WeaponRecord)?
end
