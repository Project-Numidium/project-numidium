declare extern type InputCapture with
    --- Release this capture. Repeated calls are safe.
    function Release(self): ()
end
