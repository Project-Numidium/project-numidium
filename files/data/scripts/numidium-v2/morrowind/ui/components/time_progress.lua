local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local MorrowindUI = UI.Morrowind
local Alignment = Numidium.Enum.Alignment
local Layout = require('scripts.numidium-v2.ui.layout')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local StatBar = require('scripts.numidium-v2.morrowind.ui.components.stat_bar')

local TimeProgress = {}
TimeProgress.__index = TimeProgress

function TimeProgress.CreatePanel(root, total)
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

    progress:SetValue(0, total)

    return progressPanel, progress
end

function TimeProgress.new(total, options)
    local self = setmetatable({}, TimeProgress)
    self.Total = total
    self.Options = options
    self.Elapsed = 0
    self.Modal = MorrowindUI.MessageModal.new(UI.Root, {DimBackground = false, ZIndex = 61})
    self.Modal.Root.Name = if options then options.Name else 'TrainingProgress'
    self.Modal.Panel.Visible = false

    self.Shade = Image.new(self.Modal.Root, 'black', LayoutVector.new(1, 0, 1, 0))
    self.Shade.Opacity = 0
    self.Shade.ZIndex = 2

    self.Panel, self.Bar = TimeProgress.CreatePanel(self.Modal.Root, total)
    self.Panel.Visible = options == nil
    self.Modal.Open()
    self.Connection = Numidium.Services.RunService.PreRender:Connect(function(delta) self:Update(delta) end)
    return self
end

function TimeProgress:Update(delta)
    local options = self.Options
    local fade = if options then options.Fade else 0.2
    -- Hold the completed counter on black briefly before revealing the world.
    local finish = if options then fade + options.Steps / 60 + 0.1 else fade

    self.Elapsed += if options then math.min(delta, 0.1) else delta
    self.Shade.Opacity = math.clamp(math.min(self.Elapsed, finish + fade - self.Elapsed) / fade, 0, 1)

    if options then
        local tick = math.clamp(math.floor((self.Elapsed - fade) * 60), 0, options.Steps)

        self.Panel.Visible = self.Elapsed >= fade and self.Elapsed <= finish

        if tick ~= self.LastTick then
            self.LastTick = tick
            self.Bar:SetValue(tick, options.Steps)
            self.Bar.Caption.Text = math.floor(tick * self.Total / options.Steps) .. '/' .. self.Total
        end
    else
        local tick = math.floor(self.Elapsed * 60)

        self.Bar:SetValue(math.min(tick, self.Total), self.Total)
        self.Panel.Visible = tick <= self.Total
    end

    if self.Elapsed >= finish + fade then
        self.Connection:Disconnect()
        self.Modal.Close()
        self.Modal.Root:Destroy()

        if options and options.OnFinished then
            options.OnFinished()
        end
    end
end

return table.freeze(TimeProgress)
