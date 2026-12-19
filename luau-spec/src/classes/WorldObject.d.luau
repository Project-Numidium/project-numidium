declare extern type WorldObject extends Object with
    read Record: WorldObjectRecord?
    --- CLIENT world-space minimum and maximum. Both are absent for objects without loaded bounds.
    function GetBoundingBox(self): (Vector3?, Vector3?)
    read Position: Vector3
    read Rotation: Quaternion
    read Transform: Transform
end
