local UI = OpenMW.UI
local LayoutVector = UI.LayoutVector
local GridTrack = UI.GridTrack
local Fill = LayoutVector.new(1, 0, 1, 0)
local SoundService = OpenMW.Services.SoundService
local Layout = require('scripts.omw-v2.ui.layout')
local Box = require('scripts.omw-v2.ui.morrowind.box')
local Interaction = require('scripts.omw-v2.ui.components.button')

local Thickness, Inset, ArrowGap = 16, 2, 4
local function GetAxisVector(Horizontal, Along, Across)
    if Horizontal then return LayoutVector.new(0, Along, 0, Across) end
    return LayoutVector.new(0, Across, 0, Along)
end

local ScrollBar = {}
ScrollBar.__index = ScrollBar

function ScrollBar.new(Panel, Name, Horizontal, Paths)
    local self = setmetatable({}, ScrollBar)
    self.Panel = Panel
    self.Horizontal = Horizontal
    self.Rail = UI.Frame.new()
    self.Rail.Name = Name .. 'Scrollbar'
    self.Rail.GridRow, self.Rail.GridColumn = if self.Horizontal then 2 else 1, if self.Horizontal then 1 else 2
    self.Rail.Parent = self.Panel.Grid
    self.Parts = Layout.Cell(self.Rail)

    local Track = Box.new()
    Track.Name = 'Track'
    if self.Horizontal then Track.GridColumn = 2 else Track.GridRow = 2 end
    Track.Parent = self.Parts
    local TrackInterior = Layout.Cell(Track, UI.Insets.new(Inset, Inset, Inset, Inset))
    self.Thumb = UI.ImageLabel.new()
    self.Thumb.Name = 'Thumb'
    self.Thumb.Source = Paths.Thumb
    local Channel = UI.Frame.new()
    Channel.Parent = TrackInterior
    self.Thumb.Parent = Channel

    self.Back, self.Forward = self:CreateArrowButton('Back', Paths.Back, -1), self:CreateArrowButton('Forward', Paths.Forward, 1)
    self.Dragging, self.ThumbLength, self.Travel = false, 0, 0
    self.Rail.PointerWheel:Connect(function(Event) self.Panel:OnWheel(Event, self.Horizontal) end)
    Track.PointerDown:Connect(function(Event)
        if Event.ButtonName ~= 'Left' then return end
        self.Dragging = true
        self:OnDrag(Event)
    end)
    Track.PointerMove:Connect(function(Event) if self.Dragging then self:OnDrag(Event) end end)
    Track.PointerUp:Connect(function(Event) if Event.ButtonName == 'Left' then self.Dragging = false end end)
    Track.InputCancelled:Connect(function() self.Dragging = false end)

    return self
end

function ScrollBar:ScrollTo(Value)
    if self.Horizontal then self.Panel:SetPosition(Value, self.Panel.Y) else self.Panel:SetPosition(self.Panel.X, Value) end
end

local function UpdateIcon(Control)
    Control.Icon.Opacity = if not Control.Root.Enabled then .5 elseif Control.Pressed then .75
        elseif Control.Hovered or Control.Focused then 1 else .9
end

function ScrollBar:CreateArrowButton(Name, Texture, Direction)
    local Icon = UI.ImageLabel.new()
    Icon.Source = Texture
    local Item = Interaction.new()
    Item.Icon = Icon
    Item.StateChanged:Connect(UpdateIcon)
    UpdateIcon(Item)
    Item.Root.Name = Name
    local TrackIndex = if Direction < 0 then 1 else 3
    if self.Horizontal then
        Item.Root.GridColumn = TrackIndex
    else
        Item.Root.GridRow = TrackIndex
    end
    Item.Root.Parent = self.Parts
    Box.new(Item.Root, Fill)
    Icon.Parent = Layout.Cell(Item.Root, UI.Insets.new(Inset, Inset, Inset, Inset))
    Item.Activated:Connect(function()
        SoundService.playSound('Menu Click')
        self:ScrollTo((if self.Horizontal then self.Panel.X else self.Panel.Y) + Direction * self.Panel.WheelStep)
    end)
    return Item
end

function ScrollBar:OnDrag(Event)
    if self.Travel <= 0 then return end
    local Cursor = if self.Horizontal then Event.LocalX else Event.LocalY
    local Range = if self.Horizontal then self.Panel.RangeX else self.Panel.RangeY
    self:ScrollTo((Cursor - Inset - self.ThumbLength / 2) * Range / self.Travel)
end

function ScrollBar:Update(Visible, Length, Range, Offset)
    self.Rail.Visible = Visible
    if not Visible then
        self.Dragging = false
        return
    end
    local Gap = math.min(ArrowGap, math.floor(Length / 4))
    local ArrowSize = math.min(Thickness, math.floor((Length - 2 * Gap) / 2))
    if ArrowSize ~= self.CurrentArrowSize or Gap ~= self.CurrentGap then
        self.CurrentArrowSize, self.CurrentGap = ArrowSize, Gap
        local Tracks = {GridTrack.Pixels(ArrowSize), GridTrack.Fraction(1), GridTrack.Pixels(ArrowSize)}
        if self.Horizontal then
            self.Parts.GridTemplateColumns, self.Parts.GridColumnGap = Tracks, Gap
        else
            self.Parts.GridTemplateRows, self.Parts.GridRowGap = Tracks, Gap
        end
    end
    self.Back.SetEnabled(Range > 0)
    self.Forward.SetEnabled(Range > 0)
    local ChannelLength = math.max(0, Length - 2 * (ArrowSize + Gap + Inset))
    self.ThumbLength = math.min(ChannelLength, math.max(Thickness,
        math.floor(ChannelLength * Length / math.max(1, Length + Range))))
    self.Travel = ChannelLength - self.ThumbLength
    local Top = if Range > 0 then math.round(self.Travel * Offset / Range) else 0
    self.Thumb.Size = GetAxisVector(self.Horizontal, self.ThumbLength, Thickness - 2 * Inset)
    self.Thumb.Position = GetAxisVector(self.Horizontal, Top, 0)
end

return table.freeze({new = ScrollBar.new, Thickness = Thickness})
