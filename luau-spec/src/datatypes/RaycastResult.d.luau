--- Frozen result for the nearest hit. Misses return nil.
export type RaycastResult = {
    --- True on contact with an optional projectile clipping plane.
    Plane: boolean?,
    --- Distance traveled along the cast, in world units.
    Distance: number,
    --- Available when the surface belongs to a world object in this script's world.
    Object: WorldObject?,
    --- CLIENT placement or instance identifier, even for scenery without a replicated Object.
    ObjectId: string?,
    --- Point of contact on the surface in world coordinates.
    Position: Vector3,
    --- Surface normal in world coordinates.
    Normal: Vector3,
    --- Fraction of the requested displacement traveled before contact.
    Fraction: number,
}
