declare extern type WorldObject extends Object with
    read Record: WorldObjectRecord?
    read Position: Vector3
    read Rotation: Quaternion
    read Transform: Transform
end
