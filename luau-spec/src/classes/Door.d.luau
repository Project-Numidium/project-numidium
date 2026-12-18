declare extern type Door extends WorldObject with
    read Record: DoorRecord?
    --- Writable on SERVER for eligible swinging doors.
    IsOpen: boolean
end
