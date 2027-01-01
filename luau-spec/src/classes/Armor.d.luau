declare extern type Armor extends Item with
    read Record: (ArmorRecord | TES4WearableRecord)?
end
