declare extern type Door extends WorldObject with
    read Morrowind: MorrowindReference?
    read Owner: string
    read Faction: string
    read Locked: boolean
    read LockLevel: number
    read Trapped: boolean
    read Teleport: boolean
    read DestinationCellId: string?
    read Record: DoorRecord?
    --- Writable on SERVER for eligible swinging doors.
    IsOpen: boolean
    read IsMoving: boolean
end
