local UI = Numidium.UI
local MorrowindUI = UI.Morrowind
local LayoutVector = UI.LayoutVector
local Alignment = Numidium.Enum.Alignment
local Services = Numidium.Services
local L10N = Services.L10NService
local Translate = L10N.GetContext('Interface')
local Layout = require('scripts.numidium-v2.ui.layout')
local Controls = require('scripts.numidium-v2.morrowind.ui.inventory.controls')
local Text = require('scripts.numidium-v2.morrowind.ui.conversation.text')
local TooltipView = require('scripts.numidium-v2.morrowind.ui.tooltips.view')
local lineHeight = Services.FontService:MeasureText('Ag').Y + 2
local suffix = L10N:GetGameString('sgp', 'gp')

local SpellShop = {}
SpellShop.__index = SpellShop

function SpellShop.new(target, submit)
    local self = setmetatable({}, SpellShop)
    self.Target = target
    self.Submit = submit
    self.Modal = MorrowindUI.MessageModal.new(UI.Root, {
        Width = 450,
        Height = 290,
        DimBackground = false,
        ZIndex = 60,
    })
    self.Modal.Root.Name = 'SpellShop'
    self.Tooltip = MorrowindUI.Tooltip.new(self.Modal.Root)
    self.View = TooltipView.new(self.Tooltip)

    local body = Layout.Column(self.Modal.Content, 0, UI.Insets.new(6, 6, 6, 5))
    local heading = Controls.CreateLabel(body, L10N:GetGameString('sServiceSpellsTitle', 'Spells'))
    local prompt = Controls.CreateLabel(body, L10N:GetGameString('sSpellServiceTitle', 'Select spell to buy'))

    heading.Size = LayoutVector.new(1, 0, 0, 18)
    heading.TextColor = Text.Heading
    prompt.Size = heading.Size
    prompt.TextAlignH = Alignment.Start
    prompt.TextColor = Text.Normal

    local panel = MorrowindUI.Box.new(body, LayoutVector.new(1, 0, 0, 0))
    panel.FlexGrow = 1

    self.Scroll = MorrowindUI.ScrollPanel.new({WheelStep = lineHeight * 3})
    self.Scroll.Root.Parent = Layout.Cell(panel, UI.Insets.new(4, 3, 4, 3))
    self.Footer = Layout.Row(body, 6, UI.Insets.new(2, 6, 0, 0))
    self.Footer.Size = LayoutVector.new(1, 0, 0, 30)
    return self
end

function SpellShop:Choose(index)
    if self.Waiting then
        return
    end

    self.Tooltip:Hide()
    self.Waiting = self.Submit(index)
end

function SpellShop:AddFocusTarget(root)
    table.insert(self.Buttons, root)
    local index = #self.Buttons

    root.KeyDown:Connect(function(event) self:Navigate(index, event.ScanCodeName) end)
    root.GamepadButtonDown:Connect(function(event) self:Navigate(index, event.ButtonName) end)
end

function SpellShop:Navigate(index, key)
    if key == 'Up' or key == 'dpup' then
        self.Buttons[(index - 2) % #self.Buttons + 1]:Focus()
    elseif key == 'Down' or key == 'dpdown' then
        self.Buttons[index % #self.Buttons + 1]:Focus()
    end
end

function SpellShop:AddSpell(spell, index, price, gold)
    local caption = spell.Name .. '  - ' .. price .. suffix
    local size = LayoutVector.new(1, 0, 0, lineHeight)
    local row

    if price <= gold then
        local button = Text.Button(self.Rows, caption, Text.Normal, function() self:Choose(index) end)

        row = button.Root
        row.Size = size
        self:AddFocusTarget(row)
        self.Scroll.RevealOnFocus(row)
    else
        -- Keep unaffordable spells available for inspection.
        row = MorrowindUI.Label.new(self.Rows, caption, size)
        row.TextAlignH = Alignment.Start
        row.TextAlignV = Alignment.Center
        row.TextColor = Text.Disabled
    end

    row.Name = spell.Id
    self.Tooltip:Bind(row, function() self.View:RenderSpell(spell, true) end)
end

function SpellShop:AddButton(caption, index)
    local button = Controls.CreateButton(self.Actions, caption)

    button.Root.MinWidth = 48
    button.Activated:Connect(function() self:Choose(index) end)
    self:AddFocusTarget(button.Root)
    return button.Root
end

function SpellShop:Show(page)
    if self.Revision == page.Revision then
        return
    end

    local data = page.Data
    local _, offset = self.Scroll.GetPosition()

    self.Tooltip:Hide()
    self.Waiting = false
    self.Revision = page.Revision
    self.Buttons = {}

    if self.Rows then
        self.Rows:Destroy()
        self.Actions:Destroy()
    end

    self.Rows = Layout.Column(self.Scroll.Content)
    local count = 0

    for index = 2, data.LastSpell do
        local spell = Numidium.Morrowind.Records.Spells:Get(page.Options[index])

        if spell then
            self:AddSpell(spell, index, data['Price' .. index], data.Gold)
            count += 1
        end
    end

    self.Scroll.Content.Size = LayoutVector.new(1, 0, 0, count * lineHeight)
    self.Actions = Layout.Row(self.Footer, 6)

    local caption = L10N:GetGameString('sGold', 'Gold') .. ': ' .. data.Gold
    local balance = MorrowindUI.Label.new(self.Actions, caption, LayoutVector.new(0, 0, 0, 24), nil, 'Gold')

    balance.FlexGrow = 1
    balance.TextAlignH = Alignment.Start
    balance.TextAlignV = Alignment.Center
    balance.TextColor = Text.Normal

    if data.Previous then
        self:AddButton(L10N:GetGameString('sPrev', 'Prev'), data.Previous)
    end

    if data.Next then
        self:AddButton(L10N:GetGameString('sNext', 'Next'), data.Next)
    end

    local close = self:AddButton(Translate('OK'), 1)
    local controller = Services.UserInputService:GetLastInputDevice() == Numidium.Enum.InputDevice.Controller
    local focus = if controller then self.Buttons[1] else close

    self.Modal.Open(focus)
    self.Scroll.SetPosition(0, if self.Offset == data.Offset then offset else 0)
    self.Offset = data.Offset
    focus:Focus()

    if data.Purchased then
        Services.SoundService.playSound('Item Gold Up')
    end
end

function SpellShop:Destroy()
    self.Modal.Close()
    self.Modal.Root:Destroy()
end

return table.freeze(SpellShop)
