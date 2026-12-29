--- Frozen client statistics. Durations are milliseconds. Optional fields are absent
--- when disabled, unsupported or awaiting a completed sample.
export type PerformanceSnapshot = {
    read Device: string,
    read Width: number,
    read Height: number,
    --- Last 120 completed presentation intervals, oldest first.
    read FrameTimes: {number},
    read Wait: number?,
    read Scene: number?,
    read Compile: number?,
    read UI: number?,
    read Acquire: number?,
    read RecordSubmit: number?,
    read Present: number?,
    --- Private session only. Rigid body simulation is part of the local simulation.
    read LocalSimulation: number?,
    read PlayerMovement: number?,
    read RigidBodyPhysics: number?,
    read ClientPreRender: number?,
    --- Completed timestamp queries can trail the CPU by two frames.
    read GPU: number?,
    read GPUPrepare: number?,
    read GPUShadows: number?,
    read GPUReflection: number?,
    read GPUMain: number?,
    read CachedCascades: number?,
    read Cascades: number?,
    --- Fraction of the reflection target covered by the current viewport.
    read ReflectionCoverage: number?,
    --- Main-view indirect models and opaque or alpha-tested paged geometry. Draws counts nonempty runs.
    read Visible: number?,
    read Culled: number?,
    read Triangles: number?,
    read Draws: number?,
    --- Loaded indirect model and page runs. Placement counts are per mesh part.
    read ModelPlacements: number?,
    read Pages: number?,
    read Placements: number?,
    read DrawGroups: number?,
    read Runs: number?,
    read TerrainChunks: number?,
    read TerrainTextures: number?,
    --- Process resident memory in bytes, where available.
    read ResidentBytes: number?,
    --- Cache counters keyed by resource name and Count, Hit, Get or Expired.
    --- Queued, Workers and Releases describe the client work and release queues.
    read Resources: {[string]: number}?,
}

export type PerformanceService = {
    --- Select client-wide monitoring. Disabling frame history clears its samples.
    SetMonitoring: (self: PerformanceService, frames: boolean, detailed: boolean, resources: boolean) -> (),
    GetSnapshot: (self: PerformanceService) -> PerformanceSnapshot,
}
