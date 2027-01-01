declare extern type OblivionSkill with
    read BaseLevel: number
    read Level: number
    --- Mastery from permanent skill level, from 0 (Novice) through 4 (Master).
    read Rank: number
end
