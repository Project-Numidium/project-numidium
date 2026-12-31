declare extern type TES4RaceRecord extends Record with
    read AthleticsBonus: number
    read HeavyArmorBonus: number
    read LightArmorBonus: number
    read AcrobaticsBonus: number
    read Description: string
    --- Strength, Intelligence, Willpower, Agility, Speed, Endurance, Personality and Luck in TES4 order.
    read MaleAttributes: {number}
    read FemaleAttributes: {number}
    read MaleHeight: number
    read MaleWeight: number
    read FemaleHeight: number
    read FemaleWeight: number
    read MaleVoiceRaceId: string
    read FemaleVoiceRaceId: string
    read MaleHairId: string
    read FemaleHairId: string
    read HairChoices: {string}
    read EyeChoices: {string}
    read HeadParts: {TES4BodyPart}
    read FemaleHeadParts: {TES4BodyPart}
    read MaleBodyParts: {TES4BodyPart}
    read FemaleBodyParts: {TES4BodyPart}
    read SymmetricShapeWeights: {number}
    read AsymmetricShapeWeights: {number}
    read TextureWeights: {number}
    read FemaleSymmetricShapeWeights: {number}
    read FemaleAsymmetricShapeWeights: {number}
    read FemaleTextureWeights: {number}
end
