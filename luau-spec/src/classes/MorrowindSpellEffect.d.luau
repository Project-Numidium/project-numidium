export type MorrowindSpellEffect = {
    Id: string,
    Name: string,
    Icon: string,
    MagnitudeUnit: "None" | "Feet" | "Level" | "Percentage" | "Points" | "TimesInt",
    MinMagnitude: number,
    MaxMagnitude: number,
    Area: number,
    Duration: number,
    NoDuration: boolean,
    AppliedOnce: boolean,
    Range: "Self" | "Touch" | "Target",
}
