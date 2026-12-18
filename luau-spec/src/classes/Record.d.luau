declare extern type Record extends Object with
    read RecordId: string
    read IsDynamic: boolean
    read Origin: "Content" | "Runtime" | "Generated"
    read Model: string
    read Morrowind: MorrowindDoorRecord?
end
