declare extern type TES4ExteriorCellRecord extends Record with
    read GridX: number
    read GridY: number
    read WorldspaceId: string
    read RegionIds: {string}
    read MapRegionId: string?
    read SoundRegionId: string?
    read WeatherRegionId: string?
end
