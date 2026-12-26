--- Read-only scene queries. Use Cell.Physics to query a specific SERVER cell.
export type PhysicsService = {
    --- Unscaled half extents of a model's collision box, or nil when unavailable.
    GetCollisionHalfExtents: (self: PhysicsService, model: string) -> Vector3?,
    --- Cast a finite ray or supply two world-space endpoints. Returns nil on a miss.
    Raycast: ((self: PhysicsService, ray: Ray, options: RaycastOptions?) -> RaycastResult?)
        & ((self: PhysicsService, origin: Vector3, destination: Vector3, options: RaycastOptions?) -> RaycastResult?),
    --- Endpoints describe the center of the sphere.
    Spherecast: (self: PhysicsService, origin: Vector3, destination: Vector3, radius: number, options: RaycastOptions?) -> RaycastResult?,
    --- Tests an upright capsule at rest using the same dimensions as Capsulecast.
    OverlapsCapsule: (self: PhysicsService, center: Vector3, radius: number, height: number, options: RaycastOptions?) -> boolean,
    --- Sweeps an upright capsule between its centers. Total height includes both rounded ends.
    Capsulecast: (self: PhysicsService, origin: Vector3, destination: Vector3, radius: number, height: number, options: RaycastOptions?) -> RaycastResult?,
}
