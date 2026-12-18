declare extern type LoadingStage with
    read Name: "Idle" | "Content" | "Records" | "Cells" | "Collision" | "Terrain" | "World" | "Player" | "Scene" | "Ready" | "Save" | "Load" | "Other"
    read Value: number
end
