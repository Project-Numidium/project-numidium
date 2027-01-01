declare extern type Actor extends WorldObject with
    read Record: ActorRecord?
    --- Full height of the actor's collision shape above its feet, in world units.
    read CollisionHeight: number
    --- Horizontal radius of the actor's collision shape, in world units.
    read CollisionRadius: number
    --- Physical half-extent along the model's forward axis, in world units.
    read CollisionHalfDepth: number
    --- The feet have ground contact, including a steep surface the actor is sliding down.
    read IsGrounded: boolean
    --- Whether water covers the actor's feet.
    read IsUnderwater: boolean
    --- Whether the centre of the collision shape is below water.
    read IsSwimming: boolean
    --- SERVER movement mode from the last physics step.
    read IsFlying: boolean?
    --- SERVER scene ray using this actor's collision filter and interaction meshes. Returns nil without a scene.
    read RaycastInteraction: ((self: Actor, ray: Ray) -> RaycastResult?)
        & ((self: Actor, origin: Vector3, destination: Vector3) -> RaycastResult?)
    --- Effective carried weight, available when the actor's load is known.
    read Encumbrance: number?
    --- Present on CLIENT while the actor is rendered.
    read Animator: Animator?
    --- Compatibility view for existing Morrowind scripts.
    read Morrowind: MorrowindActorData?
    read Inventory: Inventory?
    read Equipment: Equipment?
end
