type Constructor<T> = { new: () -> T }

export type UI = {
    Root: Widget,
    Frame: Constructor<Frame>,
    Flex: Constructor<Flex>,
    Grid: Constructor<Grid>,
    TextLabel: Constructor<TextLabel>,
    TextBox: Constructor<TextBox>,
    ImageLabel: Constructor<ImageLabel>,
    VideoFrame: Constructor<VideoFrame>,
    ScriptSettingsPage: Constructor<ScriptSettingsPage>,
    LayoutVector: { new: (xScale: number, xOffset: number, yScale: number, yOffset: number) -> LayoutVector },
    Insets: { new: (left: number, top: number, right: number, bottom: number) -> Insets },
    GridTrack: { Auto: () -> GridTrack, Pixels: (value: number) -> GridTrack, Fraction: (weight: number) -> GridTrack },
    GetViewportSize: () -> (number, number),
    GetImageSize: (source: string) -> (number, number),
    Morrowind: MorrowindUI,
}
