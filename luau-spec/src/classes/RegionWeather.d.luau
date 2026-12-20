--- Snapshot of one region. Query again for updated progress. Mutation methods are SERVER only.
export type RegionWeather = {
    RegionId: string,
    Current: WeatherRecord,
    Next: WeatherRecord?,
    TransitionStart: number?,
    TransitionDuration: number?,
    TransitionProgress: number,
    WindDirection: Vector3,
    --- World elapsed game seconds when this region next rolls weather.
    NextChange: number?,
    SetWeather: ((self: RegionWeather, weather: WeatherRecord) -> ())?,
    TransitionTo: ((self: RegionWeather, weather: WeatherRecord, seconds: number?) -> ())?,
    GetChances: ((self: RegionWeather) -> { [string]: number })?,
    --- Replace chances by weather record ID. Omitted entries have zero chance.
    SetChances: ((self: RegionWeather, chances: { [string]: number }) -> ())?,
}
