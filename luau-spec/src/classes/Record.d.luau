declare extern type Record extends Object with
    read RecordId: string
    read IsDynamic: boolean
    read Origin: "Content" | "Runtime" | "Generated"
    read EditorId: string?
    read Model: string
    read Morrowind: MorrowindDoorRecord?
end
