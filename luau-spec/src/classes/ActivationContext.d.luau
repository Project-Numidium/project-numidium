--- A read-only snapshot of a validated activation. IDs are opaque within the current world.
export type ActivationContext = {
    ActorId: string,
    CharacterId: string?,
    TargetId: string,
    Target: WorldObject?,
    TargetType: string,
    Source: "Player" | "Simulation" | "MWScript",
}
