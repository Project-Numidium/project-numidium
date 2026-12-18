declare extern type RaceRecord extends Record with
    read Description: string
    read Spells: {string}
    read SkillBonuses: {RecordSkillBonus}
    read Attributes: {RecordRaceAttribute}
    read Flags: number
    read IsPlayable: boolean
    read MaleHeight: number
    read FemaleHeight: number
    read MaleWeight: number
    read FemaleWeight: number
end
