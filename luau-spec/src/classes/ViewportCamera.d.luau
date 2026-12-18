declare extern type ViewportCamera with
    Position: Vector3
    Target: Vector3
    Up: Vector3
    Orthographic: boolean
    OrthographicHeight: number
    --- Vertical field of view in degrees.
    FieldOfView: number
    NearPlane: number
    FarPlane: number
end
