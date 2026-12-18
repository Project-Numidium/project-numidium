declare extern type PathgridRecord extends Record with
    read Points: {RecordPathPoint}
    read Edges: {RecordPathEdge}
end
