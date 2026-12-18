--- Immutable 3D vector. Multiplication and division by another vector are component-wise.
declare extern type Vector3 with
    read X: number
    read Y: number
    read Z: number
    read Magnitude: number
    --- Normalized direction, or Zero for the zero vector.
    read Unit: Vector3
    function Dot(self, other: Vector3): number
    function Cross(self, other: Vector3): Vector3
    function Lerp(self, other: Vector3, alpha: number): Vector3
    function __add(self, other: Vector3): Vector3
    function __sub(self, other: Vector3): Vector3
    function __unm(self): Vector3
    function __mul(self, other: number | Vector3): Vector3
    function __div(self, other: number | Vector3): Vector3
end
