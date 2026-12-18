--- Immutable 2D vector. Multiplication and division by another vector are component-wise.
declare extern type Vector2 with
    read X: number
    read Y: number
    read Magnitude: number
    --- Normalized direction, or Zero for the zero vector.
    read Unit: Vector2
    function Dot(self, other: Vector2): number
    function Cross(self, other: Vector2): number
    function Lerp(self, other: Vector2, alpha: number): Vector2
    function __add(self, other: Vector2): Vector2
    function __sub(self, other: Vector2): Vector2
    function __unm(self): Vector2
    function __mul(self, other: number | Vector2): Vector2
    function __div(self, other: number | Vector2): Vector2
end
