--- Creates isolated scenes in the application CLIENT and its world UI.
export type RenderTextureService = {
    --- Defaults to 512×512. Supply both dimensions to override the initial size.
    CreateViewport: (self: RenderTextureService, width: number?, height: number?) -> Viewport,
}
