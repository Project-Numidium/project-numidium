declare extern type Clothing extends Item with
    read Record: (ClothingRecord | TES4WearableRecord)?
end
