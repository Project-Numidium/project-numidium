--- Point light scoped to the active preview. Offsets are camera-relative world units.
export type PreviewLight = {
    --- Right, forward and up. Maximum distance 10000.
    Offset: Vector3,
    --- RGB intensity channels from 0 to 16.
    Color: Vector3,
    --- Positive world-space radius up to 10000.
    Radius: number,
}

--- Application CLIENT camera controls.
export type CameraService = {
    --- Native camera controls are absent when the session supplies its own scene.
    CurrentCamera: Camera?,
    --- Session scene yaw for the rendered frame in radians, or nil when no session view is active.
    GetSceneYaw: (self: CameraService) -> number?,
    --- Show a client-only actor using the session appearance policy. Offsets are relative to the camera in world units, yaw and optional horizontal camera orbit around the actor are in radians. Pass nil as attributes to clear both actor and light.
    SetActorPreview: (self: CameraService, attributes: {[string]: string | number | boolean}?, right: number?, forward: number?, height: number?, yaw: number?, light: PreviewLight?, orbit: number?) -> (),
    --- Receives the combined input for this frame before gameplay simulation.
    LookInput: Signal<LookInput>,
    --- Submit yaw and pitch deltas in radians once during LookInput.
    Rotate: (self: CameraService, yaw: number, pitch: number) -> (),
}
