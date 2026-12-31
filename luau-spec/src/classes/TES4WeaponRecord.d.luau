declare extern type TES4WeaponRecord extends ItemRecord with
    read BaseDamage: number
    read AttackSpeed: number
    read Reach: number
    read WeaponType: number
end
