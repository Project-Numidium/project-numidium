local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local markerTexture = 'textures/door_icon.dds'
local magicTextures = {
    Animal = 'textures/detect_animal_icon.dds',
    Key = 'textures/detect_key_icon.dds',
    Enchantment = 'textures/detect_enchantment_icon.dds',
    Mark = 'textures/menu_map_smark.dds',
}
local noteTexture = 'icons/map_marker_red.dds'
local hasNoteTexture = Numidium.Services.VFSService.FileExists(noteTexture)
local red = Numidium.Colors:FromHex('#cf4430')
local gold = UI.Morrowind.Constants.TextColor
local highlighted = Numidium.Colors:FromHex('#dfc99f')
local gray = Numidium.Colors:FromHex('#999999')
local white = Numidium.Colors:FromHex('#ffffff')
local fill = LayoutVector.new(1, 0, 1, 0)

-- The original MarkerButton skin samples only the top-left 8 by 8 pixels.
-- The marker frame clips the unused part of the texture at every zoom level.
local width, height = UI.GetImageSize(markerTexture)
local iconSize = LayoutVector.new(math.max(width, 8) / 8, 0, math.max(height, 8) / 8, 0)

local MapMarker = {}
MapMarker.__index = MapMarker

function MapMarker.new(parent, marker, x, y)
    local self = setmetatable({}, MapMarker)
    self.X, self.Y = x, y
    self.Kind = marker.Kind
    self.Count = marker.Count or 1

    self.Root = UI.Frame.new()
    self.Root.Name = marker.Kind .. 'Marker'
    self.Root.Parent = parent

    if magicTextures[marker.Kind] then
        self.Icon = Image.new(self.Root, magicTextures[marker.Kind], fill)
    elseif marker.Kind == 'Note' then
        -- Some installations omit the optional note icon.
        if hasNoteTexture then
            self.Icon = Image.new(self.Root, noteTexture, fill)
            self:SetColors(gray, white)
        else
            self.Icon = Image.new(self.Root, markerTexture, iconSize)
            self:SetColors(red, white)
        end
    else
        self.Icon = Image.new(self.Root, markerTexture, iconSize)
        self:SetColors(gold, highlighted)
    end

    return self
end

function MapMarker:SetColors(normal, hover)
    self.Icon.ColorTint = normal
    self.Root.PointerEnter:Connect(function() self.Icon.ColorTint = hover end)
    self.Root.PointerLeave:Connect(function() self.Icon.ColorTint = normal end)
end

function MapMarker:SetZoom(zoom)
    local size = if self.Kind == 'Note' then 16 else 8

    if self.Kind == 'Location' then
        size = math.floor(12 * zoom * math.sqrt(self.Count))
    end

    self.Root.Visible = size >= 6
    self.Root.Size = LayoutVector.new(0, size, 0, size)

    local offset = -math.floor(size / 2)
    self.Root.Position = LayoutVector.new(self.X, offset, self.Y, offset)
end

return table.freeze(MapMarker)
