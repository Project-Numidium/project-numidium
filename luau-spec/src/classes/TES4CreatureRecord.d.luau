declare extern type TES4CreatureRecord extends ActorRecord with
    read BaseScale: number
    read Parts: {string}
end
