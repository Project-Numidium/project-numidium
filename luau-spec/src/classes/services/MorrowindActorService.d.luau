--- SERVER only.
export type MorrowindActorService = {
    --- Ground actors settle on spawn by default. Pass false to keep an airborne starting position.
    Spawn: (self: MorrowindActorService, cell: Cell, recordId: string, position: Vector3, settleOnGround: boolean?) -> WorldObject,
    Destroy: (self: MorrowindActorService, object: WorldObject) -> (),
    SetPackage: (self: MorrowindActorService, actor: Actor, packageName: string, target: Actor?, destination: Vector3?, radius: number?) -> (),
    LookAt: (self: MorrowindActorService, actor: Actor, target: Actor?) -> (),
    PlayVoice: (self: MorrowindActorService, actor: Actor, path: string) -> (),
    --- Play a one-shot sound at the source for clients receiving that object.
    PlaySound3D: (self: MorrowindActorService, source: WorldObject, soundId: string, volume: number?, pitch: number?) -> (),
    PlayAnimation: (self: MorrowindActorService, actor: Actor, name: string, duration: number, marker: number?, priority: number?) -> boolean,
    GetActiveObjects: (self: MorrowindActorService) -> {Object},
}
