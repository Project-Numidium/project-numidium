local UI = Numidium.UI
local MorrowindUI = UI.Morrowind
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
    self.Dialog = MorrowindUI.MessageModal.new(UI.Root, {Width = 340, Height = 138, ZIndex = 60})

    local body = Layout.Column(self.Dialog.Content, 6, UI.Insets.new(10, 6, 10, 6))

    self.Caption = Controls.CreateLabel(body, '')
    self.Amount = Controls.CreateLabel(body, '')
    self.Slider = MorrowindUI.Slider.new()
    self.Slider.Step = 1
    self.Slider.Root.Parent = body
    self.Slider.ValueChanged:Connect(function(value)
        self.Amount.Text = tostring(value)
    end)

    local buttons = Layout.Row(body, 6)
    buttons.Size = LayoutVector.new(1, 0, 0, 24)
    buttons.FlexJustifyContent = Numidium.Enum.Justification.Center

    local ok = Controls.CreateButton(buttons, Translate('OK'))
    local cancel = Controls.CreateButton(buttons, Translate('Cancel'))

    ok.Activated:Connect(function() self:Accept() end)
    cancel.Activated:Connect(function() self:Cancel() end)

    return self
end

function Quantity:Open(selection)
    self.Selection = selection
    self.Caption.Text = selection.Item.Name
    self.Slider.Maximum = selection.Maximum or selection.Item.Count
    self.Slider.Minimum = 1
    self.Slider.Value = self.Slider.Maximum
    self.Amount.Text = tostring(self.Slider.Maximum)

    self.Dialog.Open(self.Slider.Root)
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
