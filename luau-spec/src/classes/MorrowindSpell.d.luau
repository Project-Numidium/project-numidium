export type MorrowindSpell = {
    Id: string,
    Name: string,
    Type: "Ability" | "Power" | "Spell",
    Effects: { MorrowindSpellEffect },
}
