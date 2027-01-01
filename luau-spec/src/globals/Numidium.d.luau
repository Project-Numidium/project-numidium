-- Application CLIENT entries get the UI services. Session scripts get MultiplayerService.
-- CLIENT also exposes Events.OnFrame. SERVER has no UI or presentation events.
declare Numidium: {
    --- Available to world scripts when Morrowind.esm is loaded. Game settings are server-only.
    Morrowind: {
        Records: MorrowindRecords,
        Enum: MorrowindEnum,
        Crime: MorrowindCrime?,
        --- SERVER only. QuestChanged sends the actor, quest ID, new stage and previous stage.
        Journal: {
            GetIndex: (actor: Actor, id: string) -> number,
            QuestChanged: Signal<Actor, string, number, number?>,
        }?,
        GetGameSetting: ((name: string) -> (string | number)?)?,
    }?,
    UI: UI,
    Enum: Enum,
    Colors: Colors,
    Vector2: {
        new: (x: number, y: number) -> Vector2,
        Zero: Vector2,
        One: Vector2,
    },
    Vector3: {
        new: (x: number, y: number, z: number) -> Vector3,
        Zero: Vector3,
        One: Vector3,
    },
    Ray: {
        --- Supply a nonzero displacement, or a direction and explicit positive length.
        new: (origin: Vector3, direction: Vector3, length: number?) -> Ray,
    },
    Quaternion: {
        new: (x: number, y: number, z: number, w: number) -> Quaternion,
        --- Clockwise rotations around Z, then Y, then X, in radians.
        FromEulerAngles: (x: number, y: number, z: number) -> Quaternion,
        FromAxisAngle: (axis: Vector3, radians: number) -> Quaternion,
        Identity: Quaternion,
    },
    Transform: {
        new: (position: Vector3, rotation: Quaternion?) -> Transform,
        Identity: Transform,
    },
    Events: Events,
    Services: Services,
    MorrowindServices: MorrowindServices?,
    OblivionServices: OblivionServices?,
}
