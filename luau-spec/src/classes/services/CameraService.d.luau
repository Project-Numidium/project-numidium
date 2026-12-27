--- Application CLIENT camera controls.
export type CameraService = {
    --- Native camera controls are absent when the session supplies its own scene.
    CurrentCamera: Camera?,
    --- Receives the combined input for this frame before gameplay simulation.
    LookInput: Signal<LookInput>,
    --- Submit yaw and pitch deltas in radians once during LookInput.
    Rotate: (self: CameraService, yaw: number, pitch: number) -> (),
}
