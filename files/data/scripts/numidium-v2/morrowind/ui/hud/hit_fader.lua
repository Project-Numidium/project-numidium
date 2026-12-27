local Services = Numidium.Services
local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local duration = 0.5

local HitFader = {}
HitFader.__index = HitFader

function HitFader.new(parent)
    local self = setmetatable({Remaining = 0}, HitFader)
    local image = UI.ImageLabel.new()
    image.Name = 'HitOverlay'
    image.Visible = false
    image.Enabled = false
    image.Additive = true

    if Services.VFSService.FileExists('textures/bm_player_hit_01.dds') then
        image.Source = 'textures/bm_player_hit_01.dds'
        image.Size = LayoutVector.new(1, 0, 1, 0)
    elseif Services.VFSService.FileExists('textures/player_hit_01.dds') then
        -- Display the center 60% by 50% of the base game's texture.
        image.Source = 'textures/player_hit_01.dds'
        image.Position = LayoutVector.new(-1 / 3, 0, -0.5, 0)
        image.Size = LayoutVector.new(5 / 3, 0, 2, 0)
    else
        image:Destroy()
        return self
    end

    image.Parent = parent
    self.Image = image
    return self
end

function HitFader:Play(interrupt)
    if not self.Image or not Services.SettingsService.Interface.HitFader then
        return
    end

    if interrupt == false and self.Remaining > 0 then
        return
    end

    self.Remaining = duration
    self.Image.Opacity = 1
    self.Image.Visible = true
end

function HitFader:Clear()
    if self.Remaining > 0 then
        self.Remaining = 0
        self.Image.Visible = false
    end
end

function HitFader:Update(dt)
    if self.Remaining <= 0 then
        return
    end

    if dt >= self.Remaining or not Services.SettingsService.Interface.HitFader then
        self:Clear()
        return
    end

    self.Remaining -= dt
    self.Image.Opacity = self.Remaining / duration
end

return table.freeze(HitFader)
