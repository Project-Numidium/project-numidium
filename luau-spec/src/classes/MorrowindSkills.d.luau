--- Missing or private stats return nil.
declare extern type MorrowindSkills with
    read Block: SkillStat?
    read Armorer: SkillStat?
    read MediumArmor: SkillStat?
    read HeavyArmor: SkillStat?
    read BluntWeapon: SkillStat?
    read LongBlade: SkillStat?
    read Axe: SkillStat?
    read Spear: SkillStat?
    read Athletics: SkillStat?
    read Enchant: SkillStat?
    read Destruction: SkillStat?
    read Alteration: SkillStat?
    read Illusion: SkillStat?
    read Conjuration: SkillStat?
    read Mysticism: SkillStat?
    read Restoration: SkillStat?
    read Alchemy: SkillStat?
    read Unarmored: SkillStat?
    read Security: SkillStat?
    read Sneak: SkillStat?
    read Acrobatics: SkillStat?
    read LightArmor: SkillStat?
    read ShortBlade: SkillStat?
    read Marksman: SkillStat?
    read Mercantile: SkillStat?
    read Speechcraft: SkillStat?
    read HandToHand: SkillStat?
end
