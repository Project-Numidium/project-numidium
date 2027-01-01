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
local ClassTooltip = require('scripts.numidium-v2.morrowind.ui.class.tooltip')
local MessageStack = require('scripts.numidium-v2.morrowind.ui.message_stack')
local TooltipView = require('scripts.numidium-v2.morrowind.ui.tooltips.view')
local lineHeight = Services.FontService:MeasureText('Ag').Y + 2
local suffix = L10N:GetGameString('sgp', 'gp')

local windows = {
    Repair = {
        Name = 'MerchantRepair', Width = 420, Height = 250,
        TitleKey = 'sServiceRepairTitle', Title = 'Repair Service Menu',
        PromptKey = 'sRepairServiceTitle', Prompt = 'Select item to repair',
    },
    Train = {
        Name = 'Training', Width = 320, Height = 200,
        TitleKey = 'sServiceTrainingTitle', Title = 'Training',
        PromptKey = 'sTrainingServiceTitle', Prompt = 'Select skill to train',
    },
    Spells = {
        Name = 'SpellShop', Width = 450, Height = 290,
        TitleKey = 'sServiceSpellsTitle', Title = 'Spells',
        PromptKey = 'sSpellServiceTitle', Prompt = 'Select spell to buy',
    },
    Travel = {
        Name = 'Travel', Width = 500, Height = 250,
        TitleKey = 'sServiceTravelTitle', Title = 'Travel',
        PromptKey = 'sTravelServiceTitle', Prompt = 'Select destination',
    },
}

local ServiceList = {}
ServiceList.__index = ServiceList

function ServiceList.new(target, service, submit)
    local self = setmetatable({}, ServiceList)
    self.Target = target
    self.Service = service
    self.Submit = submit

    local config = windows[service]
    local title = L10N:GetGameString(config.TitleKey, config.Title)
    local instruction = L10N:GetGameString(config.PromptKey, config.Prompt)

    self.Modal = MorrowindUI.MessageModal.new(UI.Root, {
        Width = config.Width,
        Height = config.Height,
        DimBackground = false,
        ZIndex = 60,
    })
    self.Modal.Root.Name = config.Name

    if service == 'Train' then
        self.Tooltip = ClassTooltip.new(self.Modal.Root)
        self.Skills = ServiceList.GetSkills()
    elseif service == 'Spells' or service == 'Repair' then
        self.Tooltip = MorrowindUI.Tooltip.new(self.Modal.Root)
        self.View = TooltipView.new(self.Tooltip)
    end

    local body = Layout.Column(self.Modal.Content, 0, UI.Insets.new(6, 6, 6, 5))
    local heading = Controls.CreateLabel(body, title)
    local prompt = Controls.CreateLabel(body, instruction)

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

function ServiceList.GetSkills()
    local attributes = {}
    local skills = {}

    for _, attribute in Numidium.MorrowindServices.CharacterService:GetAttributes() do
        attributes[attribute.Id] = attribute.Name
    end

    for _, skill in Numidium.MorrowindServices.CharacterService:GetSkills() do
        skill.AttributeName = attributes[skill.GoverningAttribute]
        skills[skill.Id] = skill
    end

    return skills
end

function ServiceList:Choose(index)
    if self.Waiting then
        return
    end

    if self.Tooltip then
        self.Tooltip:Hide()
    end

    self.Waiting = self.Submit(index)
end

function ServiceList:AddFocusTarget(root)
    table.insert(self.Buttons, root)
    local index = #self.Buttons

    root.KeyDown:Connect(function(event) self:Navigate(index, event.ScanCodeName, event.Shift) end)
    root.GamepadButtonDown:Connect(function(event) self:Navigate(index, event.ButtonName) end)
end

function ServiceList:Navigate(index, key, shift)
    if key == 'Tab' then
        key = if shift then 'Up' else 'Down'
    end

    if key == 'Up' or key == 'dpup' then
        self.Buttons[(index - 2) % #self.Buttons + 1]:Focus()
    elseif key == 'Down' or key == 'dpdown' then
        self.Buttons[index % #self.Buttons + 1]:Focus()
    end
end

function ServiceList:AddOffer(name, index, price, gold)
    local caption = name .. '  - ' .. price .. suffix
    local size = LayoutVector.new(1, 0, 0, lineHeight)
    local row

    if price <= gold then
        local button = Text.Button(self.Rows, caption, Text.Normal, function() self:Choose(index) end)

        row = button.Root
        row.Size = size
        self:AddFocusTarget(row)
        self.Scroll.RevealOnFocus(row)
    else
        -- Disabled buttons would also block tooltips.
        row = MorrowindUI.Label.new(self.Rows, caption, size)
        row.TextAlignH = Alignment.Start
        row.TextAlignV = Alignment.Center
        row.TextColor = Text.Disabled
    end

    row.Name = name
    return row
end

function ServiceList:AddButton(caption, index)
    local button = Controls.CreateButton(self.Actions, caption)

    button.Root.MinWidth = 48
    button.Activated:Connect(function() self:Choose(index) end)
    self:AddFocusTarget(button.Root)
    return button.Root
end

function ServiceList:Show(page)
    if self.Revision == page.Revision then
        return
    end

    local data = page.Data
    local _, offset = self.Scroll.GetPosition()

    if self.Tooltip then
        self.Tooltip:Hide()
    end

    self.Waiting = false
    self.Revision = page.Revision
    self.Buttons = {}

    if self.Rows then
        self.Rows:Destroy()
        self.Actions:Destroy()
    end

    self.Rows = Layout.Column(self.Scroll.Content)
    local count = 0

    for index = 2, data.LastOffer do
        local name = page.Options[index]
        local price = data['Price' .. index]

        if self.Service == 'Travel' then
            self:AddOffer(name, index, price, data.Gold)
        elseif self.Service == 'Repair' then
            local item = Services.WorldService:GetObjectById(name)

            if not item then
                continue
            end

            local row = self:AddOffer(item.Name, index, price, data.Gold)
            self.Tooltip:Bind(row, function()
                if item.IsValid then
                    self.View:RenderItem(item, false, false)
                end
            end)
        elseif self.Service == 'Train' then
            local skill = self.Skills[name]

            if not skill then
                continue
            end

            local row = self:AddOffer(skill.Name, index, price, data.Gold)
            row.Name = skill.Id
            self.Tooltip:Bind(row, self.Skills, skill.Id)
        else
            local spell = Numidium.Morrowind.Records.Spells:Get(name)

            if not spell then
                continue
            end

            local row = self:AddOffer(spell.Name, index, price, data.Gold)
            row.Name = spell.Id
            self.Tooltip:Bind(row, function() self.View:RenderSpell(spell, true) end)
        end

        count += 1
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

    local close = self:AddButton(Translate(page.Options[1]), 1)
    local controller = Services.UserInputService:GetLastInputDevice() == Numidium.Enum.InputDevice.Controller
    local focus = if controller then self.Buttons[1] else close

    self.Modal.Open(focus)
    self.Scroll.SetPosition(0, if self.Offset == data.Offset then offset else 0)
    self.Offset = data.Offset
    focus:Focus()

    if data.Refusal then
        local messages = MessageStack.Get()
        messages.Root:BringToFront()
        messages:Show(L10N:GetGameString(data.Refusal, ''))
    elseif data.Purchased then
        Services.SoundService.playSound(if self.Service == 'Repair' then 'Repair' else 'Item Gold Up')
    end
end

function ServiceList:Destroy()
    self.Modal.Close()
    self.Modal.Root:Destroy()
end

return table.freeze(ServiceList)
