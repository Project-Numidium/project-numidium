export type MorrowindRace = {
    Id: string,
    Name: string,
    Male: { Heads: { string }, Hairs: { string } },
    Female: { Heads: { string }, Hairs: { string } },
    SkillBonuses: { { Name: string, Description: string, Bonus: number } },
    Specials: { string },
}
