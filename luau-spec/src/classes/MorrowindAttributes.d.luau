--- Missing or private stats return nil.
declare extern type MorrowindAttributes with
    read Strength: AttributeStat?
    read Intelligence: AttributeStat?
    read Willpower: AttributeStat?
    read Agility: AttributeStat?
    read Speed: AttributeStat?
    read Endurance: AttributeStat?
    read Personality: AttributeStat?
    read Luck: AttributeStat?
end
