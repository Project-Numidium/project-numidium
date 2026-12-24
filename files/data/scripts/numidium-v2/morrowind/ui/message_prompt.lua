local UI = Numidium.UI
local MorrowindUI = UI.Morrowind
local LayoutVector = UI.LayoutVector
local Enum = Numidium.Enum
local Layout = require('scripts.numidium-v2.ui.layout')
local Text = require('scripts.numidium-v2.ui.components.text')
local LocalizeTitle = Numidium.Services.L10NService.GetContext('LuaV2Title')
local LocalizeInterface = Numidium.Services.L10NService.GetContext('Interface')

local maxTextWidth = 400
local buttonGap = 10
local buttonHeight = 24

local MessagePrompt = {}
MessagePrompt.__index = MessagePrompt

function MessagePrompt.new(width, height)
    local self = setmetatable({}, MessagePrompt)
    self.Modal = MorrowindUI.MessageModal.new(UI.Root, {
        Width = width,
        Height = height,
        DimBackground = false,
        ZIndex = 58,
    })

    return self
end

function MessagePrompt:Destroy()
    self.Modal.Close()
    self.Modal.Root:Destroy()
end

function MessagePrompt.ShowName(submit, initialName)
    local self = MessagePrompt.new(320, 97)
    local body = Layout.Column(self.Modal.Content, 3, UI.Insets.new(6, 6, 6, 6))

    self.Modal.Root.Name = 'CharacterNamePrompt'

    local caption = MorrowindUI.Label.new()
    caption.Text = LocalizeTitle('CharacterName')
    caption.TextColor = MorrowindUI.Constants.TextColor
    caption.TextAlignH = Enum.Alignment.Start
    caption.Size = LayoutVector.new(1, 0, 0, 18)
    caption.Parent = body

    local field = UI.TextBox.new()
    field.Name = 'CharacterName'
    field.Text = initialName or ''
    field.Size = LayoutVector.new(1, 0, 0, 30)
    field.Parent = body

    local confirm = MorrowindUI.Button.new({FitWidthToContent = true})
    confirm.Label.Text = LocalizeInterface('OK')
    confirm.Root.MinWidth = 48
    confirm.Root.FlexAlignSelf = Enum.Alignment.End
    confirm.Root.Size = LayoutVector.new(0, 0, 0, 23)
    confirm.Root.Parent = body

    local function SubmitName()
        local name = field.Text:match('^%s*(.-)%s*$')

        if name ~= '' and #name <= 64 then
            submit(1, name)
        else
            field:Focus()
        end
    end

    confirm.Activated:Connect(SubmitName)
    field.Submitted:Connect(SubmitName)

    self.Modal.Open(field)

    return self
end

function MessagePrompt.ShowChoices(text, options, submit, stack)
    local viewport = UI.Root.AbsoluteSize
    local limit = math.max(1, math.min(maxTextWidth, viewport.X - 30))
    local message = MorrowindUI.Label.new()

    message.Text = text
    message.TextWrapped = true
    message.MaxWidth = limit
    message.FitWidthToContent = true
    message.FitHeightToContent = true
    message.TextColor = MorrowindUI.Constants.TextColor
    message.TextAlignH = Enum.Alignment.Center
    message.TextAlignV = Enum.Alignment.Center
    message.FlexAlignSelf = Enum.Alignment.Center

    local size = message.AbsoluteSize
    local buttons = {}
    local widest = 0
    local rowWidth = (#options - 1) * buttonGap

    for index, caption in ipairs(options) do
        local button = MorrowindUI.Button.new()
        button.Label.Text = caption

        local width = math.min(limit, Text.Measure(button.Label).X + 24)
        button.Root.Size = LayoutVector.new(0, width, 0, buttonHeight)

        button.Activated:Connect(function() submit(index) end)
        table.insert(buttons, button)
        widest = math.max(widest, width)
        rowWidth += width
    end

    local vertical = stack or rowWidth > limit
    local width = math.max(size.X, if vertical then widest else rowWidth)
    local gap = if stack then 10 else 4
    local height = if vertical then #buttons * (buttonHeight + gap) - gap else buttonHeight
    local contentHeight = size.Y + 10 + height
    local scrollable = contentHeight + 20 > viewport.Y
    local self = MessagePrompt.new(width + 30 + (if scrollable then 20 else 0), contentHeight + (if stack then 30 else 20))

    self.Modal.Root.Name = 'MessagePrompt'

    local parent = self.Modal.Content

    if scrollable then
        local scroll = MorrowindUI.ScrollPanel.new()
        scroll.Content.Size = LayoutVector.new(0, width + 22, 0, contentHeight + 12)
        scroll.Root.Parent = parent

        for _, button in ipairs(buttons) do
            scroll.RevealOnFocus(button.Root)
        end

        parent = scroll.Content
    end

    local body = Layout.Column(parent, 10, UI.Insets.new(11, if stack then 11 else 6, 11, 6))

    message.Parent = body

    local actions = if vertical then Layout.Column(body, gap) else Layout.Row(body, buttonGap)
    actions.Size = LayoutVector.new(1, 0, 0, height)
    actions.FlexAlignItems = Enum.Alignment.Center
    actions.FlexJustifyContent = Enum.Justification.Center

    for index, button in ipairs(buttons) do
        button.Root.Parent = actions

        if stack then
            local function Navigate(event)
                local key = event.ScanCodeName or event.ButtonName

                if key == 'Up' or key == 'dpup' or (key == 'Tab' and event.Shift) then
                    buttons[(index - 2) % #buttons + 1].Root:Focus()
                elseif key == 'Down' or key == 'dpdown' or key == 'Tab' then
                    buttons[index % #buttons + 1].Root:Focus()
                end
            end

            button.Root.KeyDown:Connect(Navigate)
            button.Root.GamepadButtonDown:Connect(Navigate)
        end
    end

    self.Modal.Open(buttons[1].Root)

    return self
end

return table.freeze(MessagePrompt)
