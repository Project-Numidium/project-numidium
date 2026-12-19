declare extern type CellRecord extends Record with
    read RegionId: string
    read IsInterior: boolean
    read GridX: number
    read GridY: number
    read Flags: number
    read IsQuasiExterior: boolean
end
