local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local GridTrack = UI.GridTrack
local fill = LayoutVector.new(1, 0, 1, 0)
local Layout = require('scripts.numidium-v2.ui.layout')
local Box = require('scripts.numidium-v2.morrowind.ui.components.box')
local Interaction = require('scripts.numidium-v2.ui.components.button')

local thickness, inset, arrowGap = 16, 2, 4

local function GetAxisVector(horizontal, along, across)
    if horizontal then
        return LayoutVector.new(0, along, 0, across)
    end

    return LayoutVector.new(0, across, 0, along)
end

local ScrollBar = {}
ScrollBar.__index = ScrollBar

function ScrollBar.new(panel, name, horizontal, paths)
    local self = setmetatable({}, ScrollBar)
    self.Panel = panel
    self.Horizontal = horizontal

    self.Rail = UI.Frame.new()
    self.Rail.Name = name .. 'Scrollbar'

    if self.Horizontal then
        self.Rail.GridRow, self.Rail.GridColumn = 2, 1
    else
        self.Rail.GridRow, self.Rail.GridColumn = 1, 2
    end

    self.Rail.Parent = self.Panel.Grid

    self.Parts = Layout.Cell(self.Rail)

    local track = Box.new()
    track.Name = 'Track'

    if self.Horizontal then
        track.GridColumn = 2
    else
        track.GridRow = 2
    end

    track.Parent = self.Parts

    local trackInterior = Layout.Cell(track, UI.Insets.new(inset, inset, inset, inset))

    self.Thumb = UI.ImageLabel.new()
    self.Thumb.Name = 'Thumb'
    self.Thumb.Source = paths.Thumb

    local channel = UI.Frame.new()
    channel.Parent = trackInterior

    self.Thumb.Parent = channel

    self.Back, self.Forward = self:CreateArrowButton('Back', paths.Back, -1), self:CreateArrowButton('Forward', paths.Forward, 1)
    self.Travel = 0

    self.Rail.PointerWheel:Connect(function(event) self.Panel:OnWheel(event, self.Horizontal) end)
    track.PointerDown:Connect(function(event) self:OnTrackPressed(event) end)

    track.PointerMove:Connect(function(event) self:OnDrag(event) end)

    track.PointerUp:Connect(function(event)
        if event.ButtonName == 'Left' and self.Drag and self.Drag.DeviceId == event.DeviceId then
            self.Drag = nil
        end
    end)
    track.InputCancelled:Connect(function() self.Drag = nil end)

    return self
end

function ScrollBar:OnTrackPressed(event)
    if event.ButtonName ~= 'Left' or self.Drag or self.Travel <= 0 then
        return
    end

    self.Drag = {
        DeviceId = event.DeviceId,
        StartPointer = if self.Horizontal then event.UiX else event.UiY,
        StartOffset = if self.Horizontal then self.Panel.X else self.Panel.Y,
    }
end

function ScrollBar:ScrollTo(value)
    if self.Horizontal then
        self.Panel:SetPosition(value, self.Panel.Y)
    else
        self.Panel:SetPosition(self.Panel.X, value)
    end
end

local function UpdateIcon(control)
    control.Icon.Opacity = if not control.Root.Enabled then .5
        elseif control.Pressed then .75
        elseif control.Hovered or control.Focused then 1
        else .9
end

function ScrollBar:CreateArrowButton(name, texture, direction)
    local icon = UI.ImageLabel.new()
    icon.Source = texture

    local item = Interaction.new()
    item.Icon = icon

    item.StateChanged:Connect(UpdateIcon)
    UpdateIcon(item)

    item.Root.Name = name

    local trackIndex = if direction < 0 then 1 else 3

    if self.Horizontal then
        item.Root.GridColumn = trackIndex
    else
        item.Root.GridRow = trackIndex
    end

    item.Root.Parent = self.Parts
    Box.new(item.Root, fill)

    icon.Parent = Layout.Cell(item.Root, UI.Insets.new(inset, inset, inset, inset))

    item.Activated:Connect(function()
        Numidium.Services.SoundService.playSound('Menu Click')

        local offset = if self.Horizontal then self.Panel.X else self.Panel.Y

        self:ScrollTo(offset + direction * self.Panel.WheelStep)
    end)

    return item
end

function ScrollBar:OnDrag(event)
    local drag = self.Drag

    if not drag or drag.DeviceId ~= event.DeviceId or self.Travel <= 0 then
        return
    end

    local pointer = if self.Horizontal then event.UiX else event.UiY
    local delta = pointer - drag.StartPointer
    local range = if self.Horizontal then self.Panel.RangeX else self.Panel.RangeY

    self:ScrollTo(drag.StartOffset + delta * range / self.Travel)
end

function ScrollBar:Update(visible, length, range, offset)
    self.Rail.Visible = visible

    if not visible then
        self.Drag = nil
        return
    end

    local gap = math.min(arrowGap, math.floor(length / 4))
    local arrowSize = math.min(thickness, math.floor((length - 2 * gap) / 2))

    if arrowSize ~= self.CurrentArrowSize or gap ~= self.CurrentGap then
        self.CurrentArrowSize, self.CurrentGap = arrowSize, gap

        local tracks = {GridTrack.Pixels(arrowSize), GridTrack.Fraction(1), GridTrack.Pixels(arrowSize)}

        if self.Horizontal then
            self.Parts.GridTemplateColumns, self.Parts.GridColumnGap = tracks, gap
        else
            self.Parts.GridTemplateRows, self.Parts.GridRowGap = tracks, gap
        end
    end

    self.Back.SetEnabled(range > 0)
    self.Forward.SetEnabled(range > 0)

    local channelLength = math.max(0, length - 2 * (arrowSize + gap + inset))

    local thumbLength = math.min(channelLength, math.max(thickness,
        math.floor(channelLength * length / math.max(1, length + range))))

    self.Travel = channelLength - thumbLength

    local top = if range > 0 then math.round(self.Travel * offset / range) else 0

    self.Thumb.Size = GetAxisVector(self.Horizontal, thumbLength, thickness - 2 * inset)
    self.Thumb.Position = GetAxisVector(self.Horizontal, top, 0)
end

return table.freeze({new = ScrollBar.new, Thickness = thickness})
