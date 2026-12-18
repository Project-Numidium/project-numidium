--- Read-only local queries against solid world geometry. Actors are excluded. A miss returns nil.
export type PhysicsService = {
    Raycast: (self: PhysicsService, origin: Vector3, destination: Vector3) -> PhysicsHit?,
    --- Endpoints describe the center of the sphere.
    Spherecast: (self: PhysicsService, origin: Vector3, destination: Vector3, radius: number) -> PhysicsHit?,
    --- Tests an upright capsule at rest using the same dimensions as Capsulecast.
    OverlapsCapsule: (self: PhysicsService, center: Vector3, radius: number, height: number) -> boolean,
    --- Sweeps an upright capsule between its centers. Total height includes both rounded ends.
    Capsulecast: (self: PhysicsService, origin: Vector3, destination: Vector3, radius: number, height: number) -> PhysicsHit?,
}
