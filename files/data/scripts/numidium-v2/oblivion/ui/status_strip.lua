local UI = Numidium.UI
local Vector2 = Numidium.Vector2
local Records = Numidium.Services.RecordService
local Artwork = require('scripts.numidium-v2.oblivion.ui.components.artwork')
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')

local StatusStrip = {}
StatusStrip.__index = StatusStrip

local function Icon(path, fallback)
    if not path or path == '' then
        return fallback.Source
    end

    return 'textures/menus/icons/' .. string.gsub(path, '\\', '/')
end

function StatusStrip.new(parent)
    return setmetatable({Parent = parent}, StatusStrip)
end

function StatusStrip:Layout(scale)
    if self.Root then
        self.Root:Destroy()
    end

    self.Scale = scale
    self.Root = UI.Frame.new()
    self.Root.Position = Artwork.Layout(0, 80 * scale, 1, -110 * scale)
    self.Root.Size = Artwork.Layout(0, 620 * scale, 0, 90 * scale)
    self.Root.Parent = self.Parent

    local function Image(texture, x, y, width, height)
        return Artwork.Image(self.Root, texture, x * scale, y * scale, width * scale, height * scale)
    end

    self.Bars = {}
    for i, name in {'Health', 'Magicka', 'Fatigue'} do
        local texture = Theme.Ribbons[name]
        local y = 14 + (i - 1) * 18
        -- The original menu dimensions crop the power-of-two textures.
        Image(texture.Empty, 0, y, texture.Empty.Width, texture.Empty.Height)
        local fill = UI.Frame.new()
        Artwork.Place(fill, 11 * scale, (y + 2) * scale, 163 * scale, 11 * scale)
        fill.Parent = self.Root
        Artwork.Image(fill, texture.Full, 0, 0, texture.Full.Width * scale, texture.Full.Height * scale)
        self.Bars[name] = {
            Fill = fill,
            Slider = Image(Theme.RibbonSlider, 174, y, 16, 16),
            Y = y,
        }
    end

    self.Weapon = Image(Theme.HandToHand, 232, 12, 64, 64)
    self.Magic = Image(Theme.DefaultMagic, 328, 12, 64, 64)
    self.WeaponId = nil
    self.SpellId = nil

    local background = Image(Theme.CompassBack, 405, 8, 200, 68)
    -- The stock backing occupies only the top left of a padded DDS.
    background.UVSize = Vector2.new(200 / Theme.CompassBack.Width, 68 / Theme.CompassBack.Height)
    background.Opacity = 0.27

    self.Face = Image(Theme.CompassFace, 410, 11, 200, 62)
    self.Face.UVSize = Vector2.new(200 / Theme.CompassFace.Width, 62 / Theme.CompassFace.Height)
    self.Offset = nil
    Image(Theme.CompassFrame, 396, 0, 256, 128)
end

function StatusStrip:Update(actor, yaw, scale)
    if self.Scale ~= scale then
        self:Layout(scale)
    end

    for name, bar in self.Bars do
        local maximum = actor:GetAttribute('Max' .. name) or 0
        local value = actor:GetAttribute(name) or 0
        local ratio = if maximum > 0 then math.clamp(value / maximum, 0, 1) else 0
        if bar.Ratio ~= ratio then
            bar.Ratio = ratio
            bar.Fill.Visible = ratio > 0
            bar.Fill.Size = Artwork.Layout(0, 163 * ratio * scale, 0, 11 * scale)
            bar.Slider.Position = Artwork.Layout(0, (11 + 163 * ratio) * scale, 0, bar.Y * scale)
        end
    end

    local equipment = actor.Equipment
    local weapon = equipment and equipment:GetRecord('CarriedRight')
    local weaponId = if weapon then weapon.RecordId else actor:GetAttribute('EquippedWeaponId') or ''
    if self.WeaponId ~= weaponId then
        self.WeaponId = weaponId
        local record = weapon or (weaponId ~= '' and Records:GetRecord(weaponId))
        self.Weapon.Source = if record then Icon(record.Icon, Theme.DefaultWeapon) else Theme.HandToHand.Source
    end

    local spellId = actor:GetAttribute('SelectedSpellId') or ''
    if self.SpellId ~= spellId then
        self.SpellId = spellId
        local spell = spellId ~= '' and Records:GetRecord(spellId)
        local effect = spell and spell.Effects[1]
        self.Magic.Source = Icon(effect and effect.Icon, Theme.DefaultMagic)
    end

    -- Scroll the sampled region, keeping the frame fixed even for subpixel turns.
    local offset = 768 - 100 + yaw % (2 * math.pi) * 768 / (2 * math.pi)

    if self.Offset ~= offset then
        self.Offset = offset
        self.Face.UVOffset = Vector2.new(offset / Theme.CompassFace.Width, 0)
    end
end

return table.freeze(StatusStrip)
