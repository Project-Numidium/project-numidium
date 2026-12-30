declare extern type TES4RegionRecord extends Record with
    read WorldspaceId: string?
    read Sounds: {TES4RegionSound}
end
