declare extern type Actor extends WorldObject with
    read Record: ActorRecord?
    --- Full height of the actor's collision shape above its feet, in world units.
    read CollisionHeight: number
    --- Horizontal radius of the actor's collision shape, in world units.
    read CollisionRadius: number
    --- Effective carried weight, available when the actor's load is known.
    read Encumbrance: number?
    --- Present on CLIENT while the actor is rendered.
    read Animator: Animator?
    read Morrowind: MorrowindActor?
    read Inventory: Inventory?
    read Equipment: Equipment?
end
