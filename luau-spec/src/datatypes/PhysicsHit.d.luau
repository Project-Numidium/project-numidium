--- Frozen query result.
export type PhysicsHit = {
    --- Contact point on the surface in world coordinates.
    Position: Vector3,
    Normal: Vector3,
    --- Fraction of the requested displacement before the first contact.
    Fraction: number,
}
