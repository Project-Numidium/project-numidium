declare extern type VSyncMode with
    read Name: "Disabled" | "Enabled" | "Adaptive"
    read Value: number
end
