local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Services = Numidium.Services
local Localize = Services.L10NService.GetContext('LuaV2Title')
local Artwork = require('scripts.numidium-v2.oblivion.ui.components.artwork')
local Button = require('scripts.numidium-v2.oblivion.ui.components.button')
local Confirmation = require('scripts.numidium-v2.oblivion.ui.components.confirmation')
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')

local Choices = {}
Choices.__index = Choices
local pageSize = 6

function Choices.new(owner)
    local self = setmetatable({}, Choices)
    self.Owner = owner
    self.Root = UI.Frame.new()
    self.Root.Name = 'Choices'
    self.Root.Visible = false
    self.Root.Overlay = true
    self.Root.ZIndex = 3
    self.Root.Parent = owner.Root
    self.Title = UI.TextLabel.new()
    self.Title.TextAlignH = Numidium.Enum.Alignment.Center
    self.Title.TextAlignV = Numidium.Enum.Alignment.Center
    self.Title.TextColor = Theme.Normal
    self.Title.ZIndex = 1
    self.Title.Parent = self.Root
    self.Description = UI.TextLabel.new()
    self.Description.TextColor = Theme.Normal
    self.Description.TextAlignH = Numidium.Enum.Alignment.Center
    self.Description.TextAlignV = Numidium.Enum.Alignment.Center
    self.Description.TextWrapped = true
    self.Description.ZIndex = 1
    self.Description.Parent = self.Root
    self.Buttons = {}

    for index = 1, pageSize + 3 do
        local button = Button.new('Choice' .. index, '')
        button.Root.Parent = self.Root
        button.Root.ZIndex = 1
        button.Activated:Connect(function()
            local row = self.Rows[index]

            self:Close()
            if row.Select then
                row.Select()
            end
        end)
        self.Buttons[index] = button
    end

    return self
end

function Choices:Close()
    if self.Capture then
        self.Capture:Release()
        self.Capture = nil
        self.Root.Visible = false
        self.Rows = nil
    end
end

function Choices:Resize(width, height)
    local scale = math.min(width / 1280, height / 960)
    local extra = if self.Description.Visible then 165 else 0
    local w, h = math.round((if self.Side then 630 else 1030) * scale), math.round((160 + extra + 64 * #self.Rows) * scale)

    self.Root.Size = LayoutVector.new(0, w, 0, h)
    self.Root.Position = LayoutVector.new(if self.Side then 0.735 else 0.5, -math.floor(w / 2), 0.5, -math.floor(h / 2))

    if self.Paper then
        self.Paper:Destroy()
    end

    self.Paper = UI.Frame.new()
    self.Paper.Size = LayoutVector.new(1, 0, 1, 0)
    self.Paper.Parent = self.Root
    Artwork.Panel(self.Paper, w, h, scale)

    local function Size(text, size)
        local pixels = math.max(1, math.round(size * scale))
        local measured = Services.FontService:MeasureText(text, {TextSize = pixels}).X

        return math.max(1, math.floor(pixels * math.min(1, (if self.Side then 520 else 880) * scale / math.max(measured, 1))))
    end

    self.Title.TextSize = Size(self.Title.Text, 34)
    self.Title.Size = LayoutVector.new(1, 0, 0, math.round(70 * scale))
    self.Title.Position = LayoutVector.new(0, 0, 0, math.round(40 * scale))
    self.Description.TextSize = math.max(1, math.round(26 * scale))
    self.Description.Size = LayoutVector.new(0.85, 0, 0, math.round(extra * scale))
    self.Description.Position = LayoutVector.new(0.075, 0, 0, math.round(106 * scale))

    for index, button in self.Buttons do
        local row = self.Rows[index]
        button.Root.Visible = row ~= nil

        if row then
            button.Label.Text = row.Text
            button.ClickSound = if index == #self.Rows then Theme.Sounds.Cancel else Theme.Sounds.Accept
            local size = Button.ResizeChoice(button, Size(row.Text, 28), scale)

            button.Root.Position = LayoutVector.new(0.5, -math.floor(size / 2), 0, math.round((48 + extra + index * 64) * scale))
        end
    end
end

function Choices:Show(title, items, cancel, page, description, backLabel)
    page = page or 1
    self.Owner.Modal = self
    self.Title.Text = title
    self.Description.Visible = description ~= nil
    self.Description.Text = description or ''
    self.Rows = {}

    for index = (page - 1) * pageSize + 1, math.min(page * pageSize, #items) do
        table.insert(self.Rows, items[index])
    end

    local function Page(key, number)
        table.insert(self.Rows, {Text = Localize(key), Select = function() self:Show(title, items, cancel, number, description, backLabel) end})
    end

    if page > 1 then
        Page('PreviousPage', page - 1)
    end
    if page * pageSize < #items then
        Page('NextPage', page + 1)
    end
    table.insert(self.Rows, {Text = backLabel or Localize('Cancel'), Select = cancel})
    self:Resize(UI.GetViewportSize())
    self.Root.Visible = true
    self.Root:BringToFront()
    self.Capture = Services.UIService:CaptureInput(self.Root, {
        InitialFocus = self.Buttons[1].Root,
        CursorMode = Numidium.Enum.CursorMode.Free,
    })
end

function Choices:OnInput(key)
    if key == 'Escape' or key == 'b' or key == 'start' then
        self.Buttons[#self.Rows]:FireActivated()
    elseif key == 'Up' or key == 'dpup' or key == 'Down' or key == 'dpdown' or key == 'Tab' then
        local step = if key == 'Up' or key == 'dpup' then -1 else 1

        for index, button in self.Buttons do
            if button.Focused then
                self.Buttons[(index - 1 + step) % #self.Rows + 1].Root:Focus()
                return
            end
        end
        self.Buttons[1].Root:Focus()
    end
end

function Choices:Prompt(message, action, accept, entry, cancel)
    local key = if entry then 'Form' else 'Alert'
    local dialog = self[key]

    if not dialog then
        dialog = Confirmation.new(self.Owner.Root)
        self[key] = dialog

        if entry then
            dialog:AddEntry(entry.Validate)
        end

        dialog.Confirmed:Connect(function()
            local value = dialog.Entry and dialog.Entry.Text
            if dialog.Entry then
                dialog.Entry.Text = ''
            end
            if dialog.Accept then
                dialog.Accept(value)
            end
        end)
        dialog.Cancelled:Connect(function()
            if dialog.Entry then
                dialog.Entry.Text = ''
            end
            if dialog.Back then
                dialog.Back()
            end
        end)
    end

    if entry then
        dialog.Entry.Masked = entry.Masked == true
        dialog.Entry.Text = entry.Default or ''
        dialog.Validate = entry.Validate
        dialog.Invalid = entry.Invalid
    end

    dialog.Accept = accept
    dialog.Back = cancel
    self.Owner.Modal = dialog
    dialog:Open(message, action)
end

return table.freeze(Choices)
