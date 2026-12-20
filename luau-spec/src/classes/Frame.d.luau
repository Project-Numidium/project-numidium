declare extern type Frame extends Widget with
    Overlay: boolean
    --- Raises an overlay and its children together for drawing and hit testing.
    function BringToFront(self): ()
end
