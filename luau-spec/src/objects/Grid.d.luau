declare extern type Grid extends Widget with
    GridTemplateRows: { GridTrack }
    GridTemplateColumns: { GridTrack }
    GridAlignItems: Alignment
    GridJustifyItems: Alignment
    GridRowGap: number
    GridColumnGap: number
end
