declare extern type RegionRecord extends Record with
    read SleepListId: string
    read MapColor: number
    read WeatherChances: { { WeatherId: string, Chance: number } }
end
