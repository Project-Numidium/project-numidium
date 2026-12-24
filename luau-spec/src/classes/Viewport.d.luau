declare extern type Viewport with
    read Root: SceneNode
    read Camera: ViewportCamera
    --- Assign to ImageLabel.Source. The image follows subsequent resizes.
    read Texture: ImageResource
    read Width: number
    read Height: number
    --- Update model controllers continuously while visible.
    Animated: boolean
    LightDirection: Vector3
    LightColor: Color
    AmbientColor: Color
    BackgroundColor: Color
    BackgroundTransparency: number
    --- Both dimensions must be integers between 1 and 2048.
    function Resize(self, width: number, height: number): ()
    --- Refresh the player's equipment and redraw the next time the image is visible.
    --- Optionally omit equipment slots from this preview only. Omit the list to restore all slots.
    function Refresh(self, hiddenSlots: {string}?): ()
    --- Normalized image coordinates, measured from the top left. Returns nil on a miss.
    function Pick(self, x: number, y: number): SceneHit?
    function Destroy(self): ()
end
