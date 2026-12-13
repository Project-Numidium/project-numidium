declare extern type VideoFrame extends Widget with
    Source: string?
    Looped: boolean
    read PlaybackState: "Stopped" | "Pending" | "Playing" | "Ended" | "Failed"
end
