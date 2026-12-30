--- Application CLIENT camera controls.
export type CameraService = {
    --- Native camera controls are absent when the session supplies its own scene.
    CurrentCamera: Camera?,
    --- Show a client-only actor using the session appearance policy. Offsets are relative to the camera in world units, yaw is in radians. Optional fill (0 to 1) brightens only the preview. Pass nil to clear.
    SetActorPreview: (self: CameraService, attributes: {[string]: string | number | boolean}?, right: number?, forward: number?, height: number?, yaw: number?, fill: number?) -> (),
    --- Receives the combined input for this frame before gameplay simulation.
    LookInput: Signal<LookInput>,
    --- Submit yaw and pitch deltas in radians once during LookInput.
    Rotate: (self: CameraService, yaw: number, pitch: number) -> (),
}
