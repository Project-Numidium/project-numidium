--- Shared scene query filters. Lists and Observer require live objects from this world.
export type RaycastOptions = {
    --- Raycast only. Test rendered meshes on CLIENT or interaction meshes on SERVER.
    read Visual: boolean?,
    --- Defaults to true. Set false to include living actor bodies. CLIENT excludes the local player.
    read IgnoreActors: boolean?,
    --- Apply the observer's interaction permissions and use their scene for global SERVER queries.
    --- To avoid a hit on the observer itself, also put it in Exclude.
    read Observer: Actor?,
    --- Restrict hits to these objects. An empty list misses everything, including terrain.
    read Include: { WorldObject }?,
    --- Objects to skip. Takes precedence over Include.
    read Exclude: { WorldObject }?,
}
