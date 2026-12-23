local UI = Numidium.UI
local MorrowindUI = UI.Morrowind
local Services = Numidium.Services
local LayoutVector = UI.LayoutVector
local Alignment = Numidium.Enum.Alignment
local Layout = require('scripts.numidium-v2.ui.layout')
local Text = require('scripts.numidium-v2.morrowind.ui.conversation.text')
local LocalizeInterface = Services.L10NService.GetContext('Interface')

local Persuasion = {}
Persuasion.__index = Persuasion

local function Measure(text)
    return math.ceil(Services.FontService:MeasureText(text).X)
end

function Persuasion.new(page, submit)
    local self = setmetatable({}, Persuasion)
    self.Buttons = {}

    local title = Services.L10NService:GetGameString('sPersuasionMenuTitle', 'Persuasion')
    local gold = Services.L10NService:GetGameString('sGold', 'Gold') .. ': ' .. page.Data.Gold
    local cancel = LocalizeInterface('Cancel')
    local cancelWidth = math.max(70, Measure(cancel) + 18)
    local width = math.max(220, Measure(gold) + cancelWidth + 34, Measure(title) + 24)
    local labels = {}

    -- The first option dismisses the modal without making an attempt.
    for index = 2, #page.Options do
        local name = page.Options[index]
        local label = Services.L10NService:GetGameString('s' .. name, name)

        labels[index] = label
        width = math.max(width, Measure(label) + 36)
    end

    local lineHeight = math.max(18, Services.FontService:MeasureText('Ag').Y)
    local listHeight = lineHeight * (#page.Options - 1) + 6

    self.Modal = MorrowindUI.MessageModal.new(UI.Root, {
        Width = width,
        Height = listHeight + 78,
        Opaque = true,
        DimBackground = false,
        ZIndex = 60,
    })
    self.Modal.Root.Name = 'PersuasionModal'

    local body = Layout.Column(self.Modal.Content, 0, UI.Insets.new(8, 0, 8, 0))
    local heading = MorrowindUI.Label.new(body, title, LayoutVector.new(1, 0, 0, 32))

    heading.TextAlignH = Alignment.Center
    heading.TextAlignV = Alignment.Center
    heading.TextColor = Text.Heading

    local panel = MorrowindUI.Box.new(body, LayoutVector.new(1, 0, 0, listHeight))
    local actions = Layout.Column(panel, 0, UI.Insets.new(5, 3, 5, 3))

    for index = 2, #page.Options do
        local button = Text.Button(actions, labels[index], Text.Normal, function() submit(index) end)
        button.Root.Name = page.Options[index]
        button.Root.Size = LayoutVector.new(1, 0, 0, lineHeight)

        if index > page.Data.LastEnabled then
            button.SetEnabled(false)
            button.Label.TextColor = Text.Exhausted
        else
            self:AddFocusTarget(button.Root)
        end
    end

    local footer = Layout.Row(body, 0, UI.Insets.new(0, 8, 0, 0))
    footer.Size = LayoutVector.new(1, 0, 0, 32)

    local balance = MorrowindUI.Label.new(footer, gold, LayoutVector.new(0, 0, 0, 24), nil, 'Gold')
    balance.FlexGrow = 1
    balance.TextAlignH = Alignment.Start
    balance.TextAlignV = Alignment.Center
    balance.TextColor = Text.Normal

    local close = MorrowindUI.Button.new()
    close.Root.Name = 'Cancel'
    close.Root.Size = LayoutVector.new(0, cancelWidth, 0, 24)
    close.Label.Text = cancel
    close.Root.Parent = footer
    close.Activated:Connect(function() submit(1) end)

    self:AddFocusTarget(close.Root)
    self.Modal.Open(self.Buttons[1])
    return self
end

function Persuasion:AddFocusTarget(root)
    table.insert(self.Buttons, root)
    local index = #self.Buttons

    root.KeyDown:Connect(function(event) self:Navigate(index, event.ScanCodeName) end)
    root.GamepadButtonDown:Connect(function(event) self:Navigate(index, event.ButtonName) end)
end

function Persuasion:Navigate(index, key)
    if key == 'Up' or key == 'dpup' then
        self.Buttons[(index - 2) % #self.Buttons + 1]:Focus()
    elseif key == 'Down' or key == 'dpdown' then
        self.Buttons[index % #self.Buttons + 1]:Focus()
    end
end

function Persuasion:Destroy()
    self.Modal.Close()
    self.Modal.Root:Destroy()
end

return table.freeze(Persuasion)
