declare extern type Creature extends Actor with
    read Record: (CreatureRecord | TES4CreatureRecord)?
end
