--- Local presentation camera. Angles are in radians.
declare extern type Camera with
    Mode: CameraMode
    read QueuedMode: CameraMode?
    PrimaryMode: CameraMode
    BaseDistance: number
    TargetDistance: number
    PreferredDistance: number
    read Distance: number
    Yaw: number
    Pitch: number
    Roll: number
    ExtraRoll: number
    FirstPersonHeight: number
    FocalOffset: Vector2
    TransitionSpeed: number
    read Position: Vector3
    read Rotation: Quaternion
    read Transform: Transform
    read TrackedPosition: Vector3
    FieldOfView: number
    read BaseFieldOfView: number
    read ModeEnabled: boolean
    read ZoomEnabled: boolean
    read PreviewEnabled: boolean
    read OffsetEnabled: boolean
    read BobbingEnabled: boolean
    function SetMode(self, mode: CameraMode, force: boolean?): ()
    function InstantTransition(self): ()
    function ShowCrosshair(self, visible: boolean): ()
    function SetCollision(self, includeVisual: boolean, deferredRotation: boolean): ()
end
