local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Services = Numidium.Services
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')
local Artwork = require('scripts.numidium-v2.oblivion.ui.components.artwork')
local Button = require('scripts.numidium-v2.oblivion.ui.components.button')

local TextInput = {}
TextInput.__index = TextInput

function TextInput.new(name, placeholder)
    local self = setmetatable({}, TextInput)
    self.Placeholder = placeholder or ''
    self.Root = UI.Frame.new()
    self.Root.Name = name .. 'Field'

    self.Background = Button.new(name .. 'Background', self.Placeholder)
    self.Background.Root.Parent = self.Root
    self.Background.Activated:Connect(function() self.Entry:Focus() end)

    self.Entry = UI.TextBox.new()
    self.Entry.Name = name
    self.Entry.TextAlignH = Numidium.Enum.Alignment.Center
    self.Entry.TextColor = Theme.Normal
    self.Entry.ZIndex = 2
    self.Entry.Parent = self.Root
    self.Entry.TextChanged:Connect(function() self:UpdateAppearance() end)
    self.Entry.SelectionGained:Connect(function() self:UpdateAppearance(true) end)
    self.Entry.SelectionLost:Connect(function() self:UpdateAppearance(false) end)
    self.Entry.PointerEnter:Connect(function() self.Background.Highlight.Visible = true end)
    self.Entry.PointerLeave:Connect(function() self.Background.Highlight.Visible = false end)

    self.Left = Artwork.Image(self.Root, Theme.TitleLeft, 0, 0, 0, 0)
    self.Left.ZIndex = 3
    self.Right = Artwork.Image(self.Root, Theme.TitleRight, 0, 0, 0, 0)
    self.Right.ZIndex = 3
    return self
end

-- Assigning Text from a script does not fire the editor's TextChanged event.
function TextInput:SetText(text)
    self.Entry.Text = text
    self:UpdateAppearance()
end

function TextInput:Resize(width, scale)
    self.Scale = scale
    self.Width = width
    self.TextWidth = math.max(1, width - math.round(126 * scale))
    self.TextSize = math.max(1, math.round(28 * scale))
    self.Root.Size = LayoutVector.new(0, width, 0, math.round(70 * scale))

    Button.ResizeFloating(self.Background, self.TextSize, scale, width)
    self.Background.Root.Position = LayoutVector.new(0, 0, 0, math.round(3 * scale))

    self.Entry.TextSize = self.TextSize
    Artwork.Place(self.Entry, (width - self.TextWidth) / 2, 3 * scale, self.TextWidth, 64 * scale)
    self:UpdateAppearance()
end

function TextInput:UpdateAppearance(focused)
    if not self.Scale then
        return
    end

    local scale = self.Scale
    local empty = self.Entry.Text == ''
    local editing = if focused == nil then Services.UIService:GetFocusedWidget() == self.Entry else focused
    local label = self.Background.Label
    local display = if empty then self.Placeholder else self.Entry.Text

    -- Position the ornaments around the visible mask, independent of glyph widths.
    if not empty and self.Entry.Masked then
        display = string.rep('*', utf8.len(display) or 0)
    end

    local width = Services.FontService:MeasureText(display, {TextSize = self.TextSize}).X
    label.Visible = empty and self.Placeholder ~= '' and not editing

    if empty then
        local available = math.max(1, self.TextWidth - math.round(8 * scale))
        label.TextSize = math.max(1, math.floor(self.TextSize * math.min(1, available / math.max(1, width))))
    end

    local distance = math.min(self.TextWidth / 2, math.ceil(width / 2)) + 20 * scale
    local center = self.Width / 2

    Artwork.Place(self.Left, center - distance - 35 * scale, 27 * scale, 64 * scale, 32 * scale)
    Artwork.Place(self.Right, center + distance, 27 * scale, 64 * scale, 32 * scale)
end

return table.freeze(TextInput)
