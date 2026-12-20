export type RenderService = {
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
