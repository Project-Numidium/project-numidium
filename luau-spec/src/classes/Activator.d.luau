declare extern type Activator extends WorldObject with
    read Morrowind: MorrowindReference
    read Owner: string
    read Faction: string
    read Record: ActivatorRecord?
end
