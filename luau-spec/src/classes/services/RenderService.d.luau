export type SceneModel = {
    SetPose: (self: SceneModel, position: Vector3, direction: Vector3, age: number, roll: number?) -> (),
    Attach: (self: SceneModel, bone: string, model: string) -> (),
    SetGlow: (self: SceneModel, color: Vector3) -> (),
    SetLight: (self: SceneModel, color: Vector3, radius: number) -> (),
    LoopSound: (self: SceneModel, sound: string) -> (),
    Destroy: (self: SceneModel) -> (),
}

export type RenderService = {
    --- Client-only model. Color channels use the range 0 to 1. Roll is in radians.
    CreateModel: (self: RenderService, model: string, texture: string?) -> SceneModel,
    EmitWaterRipple: (self: RenderService, position: Vector3) -> (),
    PlayEffectAt: (self: RenderService, model: string, position: Vector3, scale: number, texture: string?) -> (),
    --- Normalized coordinates from the top left. Positive depth is measured along camera forward.
    --- Omitting depth uses the near clip plane. Invalid coordinates or unavailable projections return nil.
    WorldPointFromViewport: (self: RenderService, x: number, y: number, depth: number?) -> Vector3?,
    --- Normalized viewport coordinates, or nil outside the camera frustum. Does not check occlusion.
    ViewportPointFromWorld: (self: RenderService, point: Vector3) -> Vector2?,
    --- CLIENT. Supply the current sky, lighting blend and local precipitation/audio mix.
    PresentWeather: (self: RenderService, frame: WeatherPresentation) -> (),
    SupportsClusteredLighting: (self: RenderService) -> boolean,
    UsesDistantTerrain: (self: RenderService) -> boolean,
}
