--- Authoritative network simulation. Durations are in simulation seconds.
export type SimulationService = {
    --- SERVER. Resolve an active placement, creating a replicated handle for scenery on demand.
    ResolvePlacement: (self: SimulationService, id: string) -> WorldObject?,
    --- SERVER only. Keep a cell active without players until unpinned or the session ends.
    SetCellPinned: (self: SimulationService, name: string, pinned: boolean) -> boolean,
    --- SERVER. The placed marker's position and yaw in radians, even in an inactive cell.
    GetMarkerPlacement: (self: SimulationService, cell: string, recordId: string) -> (Vector3?, number?),
    --- SERVER. Load the destination and move a player to a valid standing position near the requested point.
    --- Omit position to use the cell's normal entry search.
    TeleportPlayer: (self: SimulationService, player: Player, cell: string, position: Vector3?, yaw: number?) -> boolean,
    --- Place a non-player actor near a point in an active cell (defaults to the current cell), resolving ground and occupancy.
    RelocateActor: (self: SimulationService, actor: Actor, position: Vector3, cell: Cell?, yaw: number?) -> boolean,
    --- Placed objects within a 3D radius in the specified active cells, independent of collision shapes.
    GetObjectsInRadius: (self: SimulationService, origin: Vector3, radius: number, cells: {Cell}) -> {WorldObject},
    GetActiveCells: (self: SimulationService) -> {Cell},

    --- Compatibility alias for NavigationService.SetLinkedPathPointsEnabled.
    SetLinkedPathPointsEnabled: (self: SimulationService, placement: Object, enabled: boolean) -> boolean,
    --- Compatibility alias for ContactService.GetActorsInTrigger.
    GetActorsInTrigger: (self: SimulationService, object: WorldObject) -> {Actor},
    --- Compatibility alias for ContactService.GetActorsStandingOn.
    GetActorsStandingOn: (self: SimulationService, object: WorldObject) -> {Actor},
    --- Compatibility alias for ContactService.GetActorsTouching.
    GetActorsTouching: (self: SimulationService, object: WorldObject) -> {Actor},
    --- Compatibility alias for ActorMovementService.MoveRelative.
    MoveRelative: (self: SimulationService, actor: Actor, velocity: Vector3, deltaSeconds: number) -> boolean?,
    --- Compatibility alias for ActorMovementService.TurnTowards.
    TurnTowards: (self: SimulationService, actor: Actor, position: Vector3, deltaSeconds: number, movementSpeed: number) -> number?,
    --- Compatibility alias for ActorMovementService.AirborneStep.
    AirborneStep: Signal<Actor, number, boolean, boolean, boolean, number>?,
    --- Compatibility alias for AnimationService.AnimationMarker.
    AnimationMarker: Signal<string>,
    --- Compatibility alias for AnimationService.GetAnimationKeys.
    GetAnimationKeys: (self: SimulationService, path: string, group: string) -> {[string]: number},
    --- Compatibility alias for AnimationService.GetAnimationEvents.
    GetAnimationEvents: (self: SimulationService, path: string, startTime: number, endTime: number) -> {{Time: number, Text: string}},
    --- Compatibility alias for AnimationService.GetAnimationVelocity.
    GetAnimationVelocity: (self: SimulationService, path: string, bone: string, startTime: number, endTime: number) -> number,
    --- Compatibility alias for AnimationService.SampleAttachment.
    SampleAttachment: (self: SimulationService, path: string, time: number, model: string, bone: string, part: string?, socket: string?, partTime: number?) -> Vector3?,
    --- Compatibility alias for MorrowindServices.ActorService.Spawn.
    Spawn: ((self: SimulationService, cell: Cell, recordId: string, position: Vector3, settleOnGround: boolean?) -> WorldObject)?,
    --- Compatibility alias for MorrowindServices.ActorService.Destroy.
    Destroy: ((self: SimulationService, object: WorldObject) -> ())?,
    --- Compatibility alias for MorrowindServices.ActorService.SetPackage.
    SetPackage: ((self: SimulationService, actor: Actor, packageName: string, target: Actor?, destination: Vector3?, radius: number?) -> ())?,
    --- Compatibility alias for MorrowindServices.ActorService.LookAt.
    LookAt: ((self: SimulationService, actor: Actor, target: Actor?) -> ())?,
    --- Compatibility alias for MorrowindServices.ActorService.PlayVoice.
    PlayVoice: ((self: SimulationService, actor: Actor, path: string) -> ())?,
    --- Compatibility alias for MorrowindServices.ActorService.PlaySound3D.
    PlaySound3D: ((self: SimulationService, source: WorldObject, soundId: string, volume: number?, pitch: number?) -> ())?,
    --- Compatibility alias for MorrowindServices.ActorService.PlayAnimation.
    PlayAnimation: ((self: SimulationService, actor: Actor, name: string, duration: number, marker: number?, priority: number?) -> boolean)?,
    --- Compatibility alias for MorrowindServices.ActorService.GetActiveObjects.
    GetActiveObjects: ((self: SimulationService) -> {Object})?,
    --- Compatibility alias for PersistenceService.RequestAutosave.
    RequestAutosave: (self: SimulationService) -> (),
}
