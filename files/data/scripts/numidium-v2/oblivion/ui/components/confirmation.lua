local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Services = Numidium.Services
local Alignment = Numidium.Enum.Alignment
local Localize = Services.L10NService.GetContext('LuaV2Title')
local Signal = require('scripts.numidium-v2.signal')
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')
local Artwork = require('scripts.numidium-v2.oblivion.ui.components.artwork')
local Button = require('scripts.numidium-v2.oblivion.ui.components.button')

local Confirmation = {}
Confirmation.__index = Confirmation

function Confirmation.new(parent)
    local self = setmetatable({}, Confirmation)
    self.Accepted = Signal.new()
    self.Confirmed = self.Accepted.Event
    self.Dismissed = Signal.new()
    self.Cancelled = self.Dismissed.Event

    self.Root = UI.Frame.new()
    self.Root.Name = 'Confirmation'
    self.Root.Size = LayoutVector.new(1, 0, 1, 0)
    self.Root.Overlay = true
    self.Root.ZIndex = 3
    self.Root.Visible = false
    self.Root.Parent = parent

    self.Panel = UI.Frame.new()
    self.Panel.Name = 'Panel'
    self.Panel.Parent = self.Root

    self.Background = UI.Frame.new()
    self.Background.Size = LayoutVector.new(1, 0, 1, 0)
    self.Background.Parent = self.Panel

    self.Message = UI.TextLabel.new()
    self.Message.TextAlignH = Alignment.Center
    self.Message.TextAlignV = Alignment.Center
    self.Message.TextColor = Theme.Normal
    self.Message.ZIndex = 1
    self.Message.Parent = self.Panel

    self.Confirm = Button.new('Confirm', '')
    self.Confirm.Root.ZIndex = 1
    self.Confirm.Root.Parent = self.Panel
    self.Confirm.Activated:Connect(function() self:Close(true) end)

    self.Cancel = Button.new('Cancel', Localize('Cancel'))
    self.Cancel.ClickSound = Theme.Sounds.Cancel
    self.Cancel.Root.ZIndex = 1
    self.Cancel.Root.Parent = self.Panel
    self.Cancel.Activated:Connect(function() self:Close(false) end)
    return self
end

function Confirmation:AddEntry(validate, invalid)
    self.Invalid = invalid
    self.Validate = validate
    self.Field = UI.ImageLabel.new()
    self.Field.Source = 'white'
    self.Field.ColorTint = Theme.Normal
    self.Field.ZIndex = 1
    self.Field.Parent = self.Panel

    self.Entry = UI.TextBox.new()
    self.Entry.Name = 'WorldName'
    self.Entry.TextAlignH = Alignment.Center
    self.Entry.ZIndex = 1
    self.Entry.Size = LayoutVector.new(1, -12, 1, 0)
    self.Entry.Position = LayoutVector.new(0, 6, 0, 0)
    self.Entry.Parent = self.Field
    self.Entry.Submitted:Connect(function() self.Confirm:FireActivated() end)
end

function Confirmation:Resize(width, height)
    if self.Width == width and self.Height == height then
        return
    end

    self.Width, self.Height = width, height
    local scale = math.min(width / 1280, height / 960)
    local size = math.max(1, math.round(28 * scale))
    local options = {TextSize = size}
    local inner = math.round(700 * scale)
    local edge = math.round(44 * scale)
    local panelWidth = inner + 2 * edge
    local textWidth = inner - math.round(24 * scale)
    local text = Services.FontService:WrapText(self.Prompt, textWidth, options)
    local extra = Services.FontService:MeasureText(text, options).Y - size
    local fieldHeight = if self.Entry then math.round(60 * scale) else 0
    local rows = if self.Cancel.Root.Visible then 180 else 130
    local panelHeight = math.round(rows * scale) + fieldHeight + extra + 2 * edge

    self.Panel.Size = LayoutVector.new(0, panelWidth, 0, panelHeight)
    self.Panel.Position = LayoutVector.new(0.5, -math.floor(panelWidth / 2), 0.5, -math.floor(panelHeight / 2))

    if self.Paper then
        self.Paper:Destroy()
    end

    self.Paper = UI.Frame.new()
    self.Paper.Size = LayoutVector.new(1, 0, 1, 0)
    self.Paper.Parent = self.Background
    Artwork.Panel(self.Paper, panelWidth, panelHeight, scale)

    self.Message.Text = text
    self.Message.TextSize = size
    self.Message.Size = LayoutVector.new(0, inner, 0, math.round(60 * scale) + extra)
    self.Message.Position = LayoutVector.new(0, edge, 0, edge - math.round(3 * scale))

    if self.Entry then
        self.Field.Position = LayoutVector.new(0, edge + math.round(40 * scale), 0, edge + extra + fieldHeight)
        self.Field.Size = LayoutVector.new(0, inner - math.round(80 * scale), 0, math.round(52 * scale))
    end

    local buttons = if self.NegativeFirst and self.Cancel.Root.Visible then {self.Cancel, self.Confirm} else {self.Confirm, self.Cancel}
    for index, button in buttons do
        local buttonWidth = Button.ResizeChoice(button, size, scale)
        local top = edge + extra + fieldHeight + math.round((60 + (index - 1) * 50) * scale)

        button.Root.Position = LayoutVector.new(0.5, -math.floor(buttonWidth / 2), 0, top)
    end
end

function Confirmation:Open(prompt, action)
    if self.Capture then
        return
    end

    self.Cancel.Root.Visible = action ~= nil
    action = action or Localize('Dismiss')

    if self.Prompt ~= prompt or self.Confirm.Label.Text ~= action then
        self.Prompt = prompt
        self.Confirm.Label.Text = action
        self.Width = nil
    end

    self:Resize(UI.GetViewportSize())
    self.Root.Visible = true
    self.Root:BringToFront()
    local focus = if self.Cancel.Root.Visible then self.Cancel.Root else self.Confirm.Root

    if self.Entry then
        focus = if self.Entry.Text == '' then self.Entry else self.Confirm.Root
    end

    self.Capture = Services.UIService:CaptureInput(self.Root, {
        InitialFocus = focus,
        CursorMode = Numidium.Enum.CursorMode.Free,
    })
end

function Confirmation:Close(accepted)
    if not self.Capture then
        return
    end

    if accepted and self.Entry and not self.Validate(self.Entry.Text) then
        self.Prompt = Localize(self.Invalid or 'MPInvalidName')
        self.Width = nil
        self:Resize(UI.GetViewportSize())
        self.Entry:Focus()
        return
    end

    self.Capture:Release()
    self.Capture = nil
    self.Root.Visible = false

    if accepted then
        self.Accepted:Fire()
    else
        self.Dismissed:Fire()
    end
end

function Confirmation:OnInput(key)
    if key == 'Escape' or key == 'b' then
        if self.Cancel.Root.Visible then
            self.Cancel:FireActivated()
        else
            self.Confirm:FireActivated()
        end
    elseif self.Entry and key == 'start' then
        self.Confirm:FireActivated()
    elseif self.Cancel.Root.Visible and (key == 'Up' or key == 'Down' or key == 'dpup' or key == 'dpdown' or key == 'Tab') then
        local step = if key == 'Up' or key == 'dpup' then -1 else 1
        local items = {self.Confirm.Root, self.Cancel.Root, self.Entry}
        local current = table.find(items, Services.UIService:GetFocusedWidget()) or 1

        items[(current - 1 + step) % #items + 1]:Focus()
    end
end

return table.freeze(Confirmation)
