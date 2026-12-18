declare extern type VideoFrame extends Widget with
    Source: string?
    Looped: boolean
    --- Fill the available rectangle. Defaults to false to preserve the video aspect ratio.
    Stretch: boolean
    read PlaybackState: "Stopped" | "Pending" | "Playing" | "Ended" | "Failed"
end
