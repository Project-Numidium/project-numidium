declare extern type WorldObject extends Object with
    read Record: WorldObjectRecord?
    --- CLIENT world-space minimum and maximum. Both are absent for objects without loaded bounds.
    function GetBoundingBox(self): (Vector3?, Vector3?)
    --- CLIENT. Source reference and rendered assets, including attached parts and model fallback for paged objects.
    function GetRenderInfo(self): {
        ContentFile: string?, ContentIndex: number?, ReferenceIndex: number, RecordId: string,
        Cell: string, GridX: number?, GridY: number?, Scale: number, Script: string?,
        Models: {{Part: string, Path: string, Source: string, FromTemplate: boolean,
            Textures: {{Type: string, Path: string, Source: string}}}},
    }?
    read Position: Vector3
    read Rotation: Quaternion
    read Transform: Transform
end
