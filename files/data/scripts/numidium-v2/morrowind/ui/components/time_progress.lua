local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local MorrowindUI = UI.Morrowind
local Alignment = Numidium.Enum.Alignment
local Layout = require('scripts.numidium-v2.ui.layout')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local StatBar = require('scripts.numidium-v2.morrowind.ui.components.stat_bar')

local TimeProgress = {}
TimeProgress.__index = TimeProgress

function TimeProgress.CreatePanel(root, hours)
    local center = Layout.Cell(root)
    center.ZIndex = 3

    local panel = MorrowindUI.MessageBox.new(true, true)
    local progressPanel = panel.Root
    progressPanel.Size = LayoutVector.new(0, 219, 0, 40)
    progressPanel.GridAlignSelf = Alignment.Center
    progressPanel.GridJustifySelf = Alignment.Center
    progressPanel.Parent = center

    local track = Layout.Cell(panel.Content)
    local progress = StatBar.new(Numidium.Colors:FromHex('#35459f'), LayoutVector.new(0, 199, 0, 20))
    progress.Root.GridAlignSelf = Alignment.Center
    progress.Root.GridJustifySelf = Alignment.Center
    progress.Root.Parent = track

    progress:SetValue(0, hours)

    return progressPanel, progress
end

function TimeProgress.new(hours)
    local self = setmetatable({}, TimeProgress)
    self.Hours = hours
    self.Elapsed = 0
    self.Modal = MorrowindUI.MessageModal.new(UI.Root, {DimBackground = false, ZIndex = 61})
    self.Modal.Root.Name = 'TrainingProgress'
    self.Modal.Panel.Visible = false

    self.Shade = Image.new(self.Modal.Root, 'black', LayoutVector.new(1, 0, 1, 0))
    self.Shade.Opacity = 0
    self.Shade.ZIndex = 2

    self.Panel, self.Bar = TimeProgress.CreatePanel(self.Modal.Root, hours)
    self.Modal.Open()
    self.Connection = Numidium.Services.RunService.PreRender:Connect(function(delta) self:Update(delta) end)
    return self
end

function TimeProgress:Update(delta)
    self.Elapsed += delta
    local tick = math.floor(self.Elapsed * 60)

    self.Bar:SetValue(math.min(tick, self.Hours), self.Hours)
    self.Panel.Visible = tick <= self.Hours
    self.Shade.Opacity = math.clamp(1 - math.abs(self.Elapsed - 0.2) / 0.2, 0, 1)

    if self.Elapsed >= 0.4 then
        self.Connection:Disconnect()
        self.Modal.Close()
        self.Modal.Root:Destroy()
    end
end

return table.freeze(TimeProgress)
