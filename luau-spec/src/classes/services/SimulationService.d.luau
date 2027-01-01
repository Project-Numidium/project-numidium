--- Authoritative network simulation. Durations are in simulation seconds.
export type SimulationService = {
    --- SERVER. Resolve an active placement, creating a replicated handle for scenery on demand.
    ResolvePlacement: (self: SimulationService, id: string) -> WorldObject?,
    --- SERVER. Lowercase marker names and absolute times in seconds from a VFS keyframe file.
    GetAnimationKeys: (self: SimulationService, path: string, group: string) -> {[string]: number},
    GetAnimationEvents: (self: SimulationService, path: string, startTime: number, endTime: number) -> {{Time: number, Text: string}},
    -- Horizontal speed of a bone in model units per second.
    GetAnimationVelocity: (self: SimulationService, path: string, bone: string, startTime: number, endTime: number) -> number,
    --- Sample a bone or attached model socket in model space at an absolute clip time.
    SampleAttachment: (self: SimulationService, path: string, time: number, model: string, bone: string, part: string?, socket: string?, partTime: number?) -> Vector3?,
    --- SERVER only. Keep a cell active without players until unpinned or the session ends.
    SetCellPinned: (self: SimulationService, name: string, pinned: boolean) -> boolean,
    --- Server only. Returns false if the placement has no active linked navigation points.
    SetLinkedPathPointsEnabled: (self: SimulationService, placement: Object, enabled: boolean) -> boolean,
    --- SERVER. The placed marker's position and yaw in radians, even in an inactive cell.
    GetMarkerPlacement: (self: SimulationService, cell: string, recordId: string) -> (Vector3?, number?),
    --- SERVER. Load the destination and move a player to a valid standing position near the requested point.
    --- Omit position to use the cell's normal entry search.
    TeleportPlayer: (self: SimulationService, player: Player, cell: string, position: Vector3?, yaw: number?) -> boolean,
    --- Place a non-player actor near a point in an active cell (defaults to the current cell), resolving ground and occupancy.
    RelocateActor: (self: SimulationService, actor: Actor, position: Vector3, cell: Cell?, yaw: number?) -> boolean,
    --- Request an autosave according to the current server's save policy.
    RequestAutosave: (self: SimulationService) -> (),
    --- Placed objects within a 3D radius in the specified active cells, independent of collision shapes.
    GetObjectsInRadius: (self: SimulationService, origin: Vector3, radius: number, cells: {Cell}) -> {WorldObject},
    --- SERVER. Actors overlapping the placement's non-solid sensor geometry.
    GetActorsInTrigger: (self: SimulationService, object: WorldObject) -> {Actor},
    --- SERVER. Grounded actors supported by this placement's collision geometry.
    GetActorsStandingOn: (self: SimulationService, object: WorldObject) -> {Actor},
    --- SERVER. Actors whose movement cylinders touch this placement's collision geometry.
    GetActorsTouching: (self: SimulationService, object: WorldObject) -> {Actor},
    GetActiveCells: (self: SimulationService) -> {Cell},
    GetActiveObjects: (self: SimulationService) -> {Object},
    --- Ground actors settle on spawn by default. Pass false to keep an airborne starting position.
    Spawn: (self: SimulationService, cell: Cell, recordId: string, position: Vector3, settleOnGround: boolean?) -> WorldObject,
    Destroy: (self: SimulationService, object: WorldObject) -> (),
    SetPackage: (self: SimulationService, actor: Actor, packageName: string, target: Actor?, destination: Vector3?, radius: number?) -> (),
    --- SERVER. Step a non-player actor through collision with local velocity (right, forward, up), preserving yaw.
    MoveRelative: (self: SimulationService, actor: Actor, velocity: Vector3, deltaSeconds: number) -> boolean?,
    --- Smoothly turn a simulated NPC or creature in place. Returns remaining yaw in radians, or nil if unavailable.
    TurnTowards: (self: SimulationService, actor: Actor, position: Vector3, deltaSeconds: number, movementSpeed: number) -> number?,
    LookAt: (self: SimulationService, actor: Actor, target: Actor?) -> (),
    PlayVoice: (self: SimulationService, actor: Actor, path: string) -> (),
    --- Play a one-shot sound at the source for clients receiving that object.
    PlaySound3D: (self: SimulationService, source: WorldObject, soundId: string, volume: number?, pitch: number?) -> (),
    PlayAnimation: (self: SimulationService, actor: Actor, name: string, duration: number, marker: number?, priority: number?) -> boolean,
    AnimationMarker: Signal<string>,
    --- SERVER. Accepted airborne motion including takeoff and landing. Actor, signed vertical displacement
    --- (excluding placement and collision recovery), grounded before, grounded after, upward launch,
    --- and the accepted physics step duration in seconds (independent of render and server tick rates).
    --- Sliding along a steep surface retains ground contact.
    AirborneStep: Signal<Actor, number, boolean, boolean, boolean, number>?,
}
