--- Rigid transform. Multiplying two transforms applies the right operand first.
declare extern type Transform with
    read Position: Vector3
    read Rotation: Quaternion
    read RightVector: Vector3
    read ForwardVector: Vector3
    read UpVector: Vector3
    function Inverse(self): Transform
    function ToWorldSpace(self, localTransform: Transform): Transform
    function ToObjectSpace(self, worldTransform: Transform): Transform
    function PointToWorldSpace(self, point: Vector3): Vector3
    function PointToObjectSpace(self, point: Vector3): Vector3
    function VectorToWorldSpace(self, vector: Vector3): Vector3
    function VectorToObjectSpace(self, vector: Vector3): Vector3
    function Lerp(self, other: Transform, alpha: number): Transform
    function __mul(self, other: Transform): Transform
    function __mul(self, point: Vector3): Vector3
end
