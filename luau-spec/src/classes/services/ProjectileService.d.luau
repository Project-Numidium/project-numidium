export type Projectile = {
    Position: Vector3,
    Velocity: Vector3,
    Acceleration: Vector3,
    Radius: number,
    Remaining: number,
}

--- World scripts own each flight. Advance with a physics scene for swept collision, or sample for presentation.
export type ProjectileService = {
    Create: (self: ProjectileService, position: Vector3, velocity: Vector3, acceleration: Vector3, radius: number, lifetime: number) -> Projectile,
    Sample: (self: ProjectileService, flight: Projectile, seconds: number) -> (Vector3, Vector3),
    ContactTime: (self: ProjectileService, first: Projectile, second: Projectile, seconds: number) -> number?,
    Advance: (self: ProjectileService, flight: Projectile, seconds: number, physics: PhysicsService?, options: RaycastOptions?, plane: number?) -> (RaycastResult?, number),
    Destroy: (self: ProjectileService, flight: Projectile) -> (),
}
