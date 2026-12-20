export type WeatherService = {
    --- SERVER reports region updates. CLIENT reports its local weather, or nil on leaving a region.
    WeatherChanged: Signal<RegionWeather?>,
    GetProfiles: (self: WeatherService) -> { WeatherRecord },
    --- CLIENT can only see regions in its replication area.
    GetRegionWeather: (self: WeatherService, region: RegionRecord | string) -> RegionWeather?,
    GetLocalWeather: ((self: WeatherService) -> RegionWeather?)?,
}
