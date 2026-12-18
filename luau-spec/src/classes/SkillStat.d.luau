declare extern type SkillStat extends AttributeStat with
    --- Fraction of the next rank, from zero up to one.
    read Progress: number?
    --- SERVER only. Apply the game's skill use and specialization multipliers.
    function Use(self, scale: number?): boolean
    --- SERVER only. Add a positive number of ranks directly, including fractional ranks.
    function AddExperience(self, amount: number): boolean
end
