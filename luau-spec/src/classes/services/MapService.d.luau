--- World CLIENT. Local coordinates are north-up tiles. World image coordinates are pixels.
export type MapService = {
    --- Initialize the world image once per session. The palette is a 256 by 1 texture.
    Configure: (self: MapService, palette: string, pixelsPerTile: number?) -> (),
    GetState: (self: MapService) -> {
        Name: string, CellName: string, Exterior: boolean, GridX: number?, GridY: number?,
        Revision: number, Left: number, Right: number, Top: number, Bottom: number,
        TileSize: number, WorldTileSize: number?, TileWorldSize: number, X: number, Y: number, WorldX: number, WorldY: number,
        Heading: number, Fog: boolean,
    }?,
    GetTile: (self: MapService, x: number, y: number) -> (ImageResource?, ImageResource?),
    --- Returns the base map, exploration overlay and the palette color used for empty terrain.
    GetWorldImage: (self: MapService) -> (ImageResource?, ImageResource?, Color?),
    --- Convert horizontal world coordinates into local tile coordinates, including interior rotation.
    ProjectLocal: (self: MapService, x: number, y: number) -> (number?, number?),
    --- Reveal a disc on loaded local tiles. The radius is in tiles.
    RevealArea: (self: MapService, x: number, y: number, radius: number) -> (),
    --- Zero is fully revealed. One is opaque or unavailable.
    GetFogOpacity: (self: MapService, x: number, y: number) -> number,
    --- Copy an exterior tile to the world overlay. Returns false while the tile is unavailable.
    ExploreTile: (self: MapService, x: number, y: number) -> boolean,
    AddLocation: (self: MapService, name: string, gridX: number, gridY: number) -> (),
    --- Publish visible marker positions to other local views, including the minimap.
    SetLocalMarkers: (self: MapService, markers: { { Name: string, X: number, Y: number } }) -> (),
    GetLocations: (self: MapService) -> { { Name: string, X: number, Y: number } },
    GetNotes: (self: MapService) -> { { Name: string, X: number, Y: number } },
    --- An empty string deletes a local note.
    SetNote: (self: MapService, x: number, y: number, text: string) -> (),
}
