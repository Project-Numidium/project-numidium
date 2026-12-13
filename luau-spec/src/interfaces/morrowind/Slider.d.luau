export type Slider = {
    Root: Frame,
    Value: number,
    Minimum: number,
    Maximum: number,
    Step: number,
    ValueChanged: Signal<number>,
    Focus: () -> (),
    Destroy: () -> (),
}
