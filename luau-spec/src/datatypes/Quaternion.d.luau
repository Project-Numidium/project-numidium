--- Unit rotation. Numidium Euler angles are in radians and positive yaw turns +Y towards +X.
declare extern type Quaternion with
    read X: number
    read Y: number
    read Z: number
    read W: number
    function Inverse(self): Quaternion
    function RotateVector(self, vector: Vector3): Vector3
    function ToEulerAngles(self): Vector3
    function Slerp(self, other: Quaternion, alpha: number): Quaternion
    function __mul(self, other: Quaternion): Quaternion
    function __mul(self, other: Vector3): Vector3
end
