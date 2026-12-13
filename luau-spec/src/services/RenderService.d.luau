export type RenderService = {
    SupportsClusteredLighting: (self: RenderService) -> boolean,
    UsesDistantTerrain: (self: RenderService) -> boolean,
}
