--- Lighting blends between two registered profiles. Intensity fades the selected
--- particle and ambient sound loops. Flash adds transient light to the scene.
export type WeatherPresentation = {
    Current: string,
    Next: string?,
    Blend: number,
    Wind: Vector3,
    NextWind: Vector3,
    UseNextEffects: boolean,
    Intensity: number,
    CloudBlend: number,
    Flash: number,
}
