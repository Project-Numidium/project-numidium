--- Immutable finite world-space ray. Direction is normalized and Length is in world units.
declare extern type Ray with
    read Origin: Vector3
    read Direction: Vector3
    read Length: number
    read Destination: Vector3
end
