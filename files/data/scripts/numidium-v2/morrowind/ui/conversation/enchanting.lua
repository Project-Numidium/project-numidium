local UI = Numidium.UI
local Size = UI.LayoutVector
local Alignment = Numidium.Enum.Alignment
local Services = Numidium.Services
local Records = Numidium.Morrowind.Records
local Enum = Numidium.Morrowind.Enum
local Layout = require('scripts.numidium-v2.ui.layout')
local Button = require('scripts.numidium-v2.ui.components.button')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local Picker = require('scripts.numidium-v2.morrowind.ui.class.picker')
local ItemPicker = require('scripts.numidium-v2.morrowind.ui.inventory.item_picker')
local TooltipView = require('scripts.numidium-v2.morrowind.ui.tooltips.view')
local ItemSounds = require('scripts.numidium-v2.morrowind.item_sounds')
local Rules = require('scripts.numidium-v2.morrowind.magic_rules')

local Enchanting = {}
Enchanting.__index = Enchanting

local function Caption(key, fallback)
    return Services.L10NService:GetGameString(key, fallback)
end

local styles = {
    [Enum.EnchantmentType.CastOnce] = {'sItemCastOnce', 'Cast Once'},
    [Enum.EnchantmentType.WhenStrikes] = {'sItemCastWhenStrikes', 'When Strikes'},
    [Enum.EnchantmentType.WhenUsed] = {'sItemCastWhenUsed', 'When Used'},
    [Enum.EnchantmentType.ConstantEffect] = {'sItemCastConstant', 'Constant Effect'},
}

function Enchanting.new(editor, name, metrics, footer, metric, personal)
    local self = setmetatable({}, Enchanting)
    self.Editor = editor
    self.Inventory = Services.PlayerService.LocalPlayer.Actor.Inventory
    local window = editor.Window
    self.Tooltip = UI.Morrowind.Tooltip.new(window.Modal.Root)
    self.View = TooltipView.new(self.Tooltip)
    self.Picker = ItemPicker.new(window.Modal, self.Inventory, self.Tooltip, function(item) self:Inspect(item) end)

    local slots = Layout.Row(name, 6)
    slots.Size = Size.new(1, 0, 0, 50)
    slots.FlexAlignItems = Alignment.Center
    self.Item = self:CreateSlot(slots, false)
    self.Gem = self:CreateSlot(slots, true)

    self.Points = metric(window, metrics, Caption('sEnchantmentMenu3', 'Enchantment') .. ':', 'sEnchantmentHelp3')
    self.Cost = metric(window, metrics, Caption('sCastCost', 'Cast Cost') .. ':', 'sEnchantmentHelp4')
    self.Charge = metric(window, metrics, Caption('sCharges', 'Charge:'), 'sEnchantmentHelp5')

    if personal and Services.SettingsService.Gameplay.ShowEnchantChance then
        self.Chance = metric(window, metrics, Caption('sEnchantmentMenu6', 'Chance') .. ':')
    end

    self.Type = Picker.CreateButton(footer, '', 100, function() self:Cycle() end)
    window:BindHelp(self.Type.Root, 'sEnchantmentHelp7')
    local spacer = UI.Frame.new()
    spacer.FlexGrow = 1
    spacer.Parent = footer
    self.Style = Enum.EnchantmentType.CastOnce
    return self
end

function Enchanting:Inspect(item)
    if item and item.IsValid then
        self.View:RenderItem(item, false, false)
    end
end

function Enchanting:CreateSlot(parent, soul)
    local title = if soul then Caption('sSoulGem', 'Soul') else Caption('sItem', 'Item')
    local label = Picker.CreateLabel(parent, title)
    label.FitWidthToContent = not soul
    label.Size = Size.new(0, 0, 0, 24)

    if soul then
        label.FlexGrow = 1
        label.TextAlignH = Alignment.End
    end

    self.Editor.Window:BindHelp(label, if soul then 'sEnchantmentHelp2' else 'sEnchantmentHelp1')
    local button = Button.new()
    local root = button.Root
    root.Size = Size.new(0, 50, 0, 50)
    root.Name = if soul then 'SoulBox' else 'ItemBox'
    root.Parent = parent
    local box = UI.Morrowind.Box.new(root, Size.new(1, 0, 1, 0))
    local highlight = Image.new(box, 'white', Size.new(1, -4, 1, -4))
    highlight.Position = Size.new(0, 2, 0, 2)
    highlight.Opacity = 0.12
    highlight.Visible = false
    local icon = Image.new(box, '', Size.new(0, 32, 0, 32))
    icon.Position = Size.new(0, 9, 0, 9)
    icon.Visible = false
    local slot = {Root = root, Icon = icon, Soul = soul}

    button.StateChanged:Connect(function(state) highlight.Visible = state.Focused or state.Hovered end)
    button.Activated:Connect(function() self:Select(slot) end)
    self.Tooltip:Bind(root, function() self:Inspect(slot.Value) end)
    return slot
end

function Enchanting:Select(slot)
    if self.Editor.Waiting or self.Editor.Popup or self.Picker:IsOpen() then
        return
    end

    self.Tooltip:Hide()

    if slot.Value then
        self:Set(slot, nil)
        return
    end

    local title = if slot.Soul then Caption('sSoulGemsWithSouls', 'Filled Soul Gems') else Caption('sEnchantItems', 'Items')
    self.Picker:Open(title, slot.Root, function(item)
        if slot.Soul then
            return item:IsA('Miscellaneous') and Rules.SoulCharge(Records, item) > 0
        end

        return Rules.CanEnchant(item)
    end, function(item)
        self:Set(slot, item)
        ItemSounds.PlayDrop(item.Record)
    end)
end

function Enchanting:Set(slot, item)
    slot.Value = item
    slot.Icon.Visible = item ~= nil

    if item then
        slot.Icon.Source = self.Picker.List:GetInfo(item).Icon
    end

    if not slot.Soul then
        self.Editor.Name.Text = if item then item.Name else ''
        self.Style = nil
    end

    self.Editor:UpdateDraft()
end

function Enchanting:Cycle()
    if not self.Editor.Waiting and not self.Editor.Popup and not self.Picker:IsOpen() then
        local index = table.find(self.Styles, self.Style)
        self.Style = self.Styles[index % #self.Styles + 1]
        self.Editor:UpdateDraft()
    end
end

function Enchanting:Show(data)
    if not self.Initialized or data.Failed then
        self.Initialized = true
        local gem

        for _, item in self.Inventory:GetItems() do
            if item.Id == data.Tool then
                gem = item
                break
            end
        end

        self:Set(self.Gem, gem)
    end
end

function Enchanting:Update(stats)
    local editor = self.Editor

    for _, slot in {self.Item, self.Gem} do
        if slot.Value and (not slot.Value.IsValid or slot.Value.Parent ~= self.Inventory) then
            slot.Value = nil
            slot.Icon.Visible = false
        end
    end

    local item = self.Item.Value
    local charge = Rules.SoulCharge(Records, self.Gem.Value)
    self.Styles = Rules.EnchantStyles(Records, Enum, item, charge)

    if not table.find(self.Styles, self.Style) then
        self.Style = self.Styles[1]
    end

    editor.Constant = self.Style == Enum.EnchantmentType.ConstantEffect

    for _, effect in editor.Effects do
        if editor.Constant then
            effect.Range = 0
            effect.Area = 0
            effect.Duration = 1
        elseif not Rules.AllowsRange(editor.Known[effect.EffectId].Flags, effect.Range) then
            effect.Range = if Rules.AllowsRange(editor.Known[effect.EffectId].Flags, 1) then 1 else 2
        end
    end

    local quote = Rules.EnchantQuote(Records, Enum, editor.Effects, item, self.Style, charge, stats, editor.Data)
    local style = styles[self.Style]
    self.Type.Label.Text = Caption(style[1], style[2])
    self.Points.Text = quote.Points .. ' / ' .. quote.Capacity
    self.Cost.Text = tostring(quote.CastCost)
    self.Charge.Text = tostring(charge)
    self.Quote = quote

    if self.Chance then
        self.Chance.Text = tostring(quote.Chance)
    end

    if quote.Count > 1 then
        self.Type.Label.Text ..= ' (' .. quote.Count .. ')'
    end

    return quote.Price
end

function Enchanting:Validate()
    if not self.Gem.Value then
        return 'sNotifyMessage52'
    elseif not self.Item.Value then
        return 'sNotifyMessage11'
    elseif self.Quote.Points > self.Quote.Capacity then
        return 'sNotifyMessage29'
    end
end

return table.freeze(Enchanting)
