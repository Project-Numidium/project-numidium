export type DisplayService = {
    GetDisplayModes: (self: DisplayService) -> { Resolution },
    SupportsGammaCorrection: boolean,
}
