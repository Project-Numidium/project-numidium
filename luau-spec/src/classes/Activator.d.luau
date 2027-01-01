declare extern type Activator extends WorldObject with
    read Morrowind: MorrowindReference?
    read Owner: string
    read Faction: string
    read Record: ActivatorRecord?
    --- SERVER may operate authored mechanisms with their linked motion tracks.
    IsOpen: boolean
    read IsMoving: boolean
end
