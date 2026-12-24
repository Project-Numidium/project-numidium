local UI = Numidium.UI
local MorrowindUI = UI.Morrowind
local Services = Numidium.Services
local Enum = Numidium.Enum
local GridTrack = UI.GridTrack
local LayoutVector = UI.LayoutVector
local Layout = require('scripts.numidium-v2.ui.layout')
local Signal = require('scripts.numidium-v2.signal')
local Controls = require('scripts.numidium-v2.morrowind.ui.inventory.controls')
local Translate = Numidium.Services.L10NService.GetContext('Interface')

local Quantity = {}
Quantity.__index = Quantity

function Quantity.new()
    local self = setmetatable({}, Quantity)

    self.Confirmed = Signal.new()
    self.Dialog = MorrowindUI.MessageModal.new(UI.Root, {
        Width = 320,
        Height = 128,
        Opaque = true,
        DimBackground = false,
        ZIndex = 60,
    })

    local body = Layout.Column(self.Dialog.Content, 7, UI.Insets.new(7, 4, 7, 0))
    self.Title = Controls.CreateLabel(body, '')
    self.Title.Size = LayoutVector.new(1, 0, 0, 25)

    local row = Layout.Grid(body, {GridTrack.Fraction(1), GridTrack.Pixels(100)}, {GridTrack.Fraction(1)},
        UI.Insets.new(5, 0, 4, 0))
    row.Size = LayoutVector.new(1, 0, 0, 24)
    row.GridColumnGap = 6
    self.Caption = Controls.CreateLabel(row, '')
    self.Caption.Size = LayoutVector.new(1, 0, 1, 0)
    self.Caption.TextAlignH = Enum.Alignment.Start

    self.Amount = UI.TextBox.new()
    self.Amount.Name = 'StackCount'
    self.Amount.Size = LayoutVector.new(1, 0, 1, 0)
    self.Amount.GridColumn = 2
    self.Amount.TextAlignH = Enum.Alignment.Center
    self.Amount.Parent = row

    self.Slider = MorrowindUI.Slider.new()
    self.Slider.Step = 1
    self.Slider.Root.Size = LayoutVector.new(1, 0, 0, 18)
    self.Slider.Root.Parent = body
    self.Slider.ValueChanged:Connect(function(value) self.Amount.Text = tostring(value) end)

    self.Amount.TextChanged:Connect(function(text) self:OnTextChanged(text) end)
    self.Amount.SelectionLost:Connect(function() self.Amount.Text = tostring(self.Slider.Value) end)
    self.Amount.Submitted:Connect(function() self:Accept() end)
    self.Amount.KeyDown:Connect(function(event) self:OnArrow(event) end)
    self.Amount.KeyRepeated:Connect(function(event) self:OnArrow(event) end)

    local buttons = Layout.Row(body, 4)
    buttons.Size = LayoutVector.new(1, 0, 0, 24)
    buttons.FlexJustifyContent = Enum.Justification.Center

    local ok = Controls.CreateButton(buttons, Translate('OK'))
    local cancel = Controls.CreateButton(buttons, Translate('Cancel'))

    ok.Activated:Connect(function() self:Accept() end)
    cancel.Activated:Connect(function() self:Cancel() end)

    return self
end

function Quantity:OnTextChanged(text)
    if not self.Selection or text == '' then
        return
    end

    if text:match('^%d+$') then
        self.Slider.Value = math.clamp(tonumber(text), 1, self.Slider.Maximum)
    end

    local normalized = tostring(self.Slider.Value)

    if text ~= normalized then
        self.Amount.Text = normalized
    end
end

function Quantity:OnArrow(event)
    if event.ScanCodeName == 'Up' or event.ScanCodeName == 'Down' then
        local delta = if event.ScanCodeName == 'Up' then 1 else -1
        self.Slider.Value = math.clamp(self.Slider.Value + delta, 1, self.Slider.Maximum)
        self.Amount.Text = tostring(self.Slider.Value)
    end
end

function Quantity:Open(selection, title)
    self.Selection = selection
    self.Title.Text = title or Services.L10NService:GetGameString('sTake', 'Take')
    local item = selection.Item
    local name = item.Name

    if item.Soul ~= '' then
        local soul = Numidium.Morrowind.Records.Creatures:Get(item.Soul)
        name ..= ' (' .. (if soul then soul.Name else item.Soul) .. ')'
    end

    self.Caption.Text = name
    local width = Services.FontService:MeasureText(name, {Font = self.Caption.Font, TextSize = self.Caption.TextSize}).X
    self.Dialog.Panel.MaxWidth = math.max(320, math.ceil(width) + 160)

    self.Slider.Maximum = selection.Maximum or item.Count
    self.Slider.Minimum = 1
    self.Slider.Value = self.Slider.Maximum
    self.Amount.Text = tostring(self.Slider.Maximum)

    local controller = Services.UserInputService:GetLastInputDevice() == Enum.InputDevice.Controller
    self.Dialog.Open(if controller then self.Slider.Root else self.Amount)
end

function Quantity:Cancel()
    self.Dialog.Close()
    self.Selection = nil
end

function Quantity:Accept()
    local selection = self.Selection

    if not selection then
        return
    end

    self:Cancel()
    selection.Count = self.Slider.Value
    self.Confirmed:Fire(selection)
end

return table.freeze({new = Quantity.new})
