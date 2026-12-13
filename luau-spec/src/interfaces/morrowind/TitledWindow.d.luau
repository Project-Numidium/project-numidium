export type TitledWindowOptions = {
    InitialWidth: number?, InitialHeight: number?, MinimumWidth: number?, MinimumHeight: number?, ViewportMargin: number?,
}

export type TitledWindow = {
    Root: Frame, Heading: TextLabel, FitViewport: () -> (), CancelDrag: () -> (), RefreshAppearance: () -> (),
}
