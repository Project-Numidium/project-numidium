local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Alignment = Numidium.Enum.Alignment
local Services = Numidium.Services
local Appearance = require('scripts.numidium-v2.oblivion.appearance')
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')
local Artwork = require('scripts.numidium-v2.oblivion.ui.components.artwork')
local Button = require('scripts.numidium-v2.oblivion.ui.components.button')
local Confirmation = require('scripts.numidium-v2.oblivion.ui.components.confirmation')
local Selector = require('scripts.numidium-v2.oblivion.ui.components.selector')
local Slider = require('scripts.numidium-v2.oblivion.ui.components.slider')
local ScrollBar = require('scripts.numidium-v2.oblivion.ui.components.scroll_bar')

local CharacterCreation = {}
CharacterCreation.__index = CharacterCreation
local pageSize = 6
local placeholder = 'Enter character name.'

local function CreateLabel(parent, centered)
    local label = UI.TextLabel.new()
    label.TextColor = Theme.Normal
    label.TextAlignH = if centered then Alignment.Center else Alignment.Start
    label.TextAlignV = Alignment.Center
    label.Parent = parent
    return label
end

local function CreateRow(parent, owner)
    local row = {}
    row.Label = CreateLabel(parent, false)
    row.Label.Font = Theme.GetSmallFont()
    row.Button = Button.new('Choice', '')
    row.Button.Root.Parent = parent
    row.Button.Activated:Connect(function() owner:Select(row.Item) end)
    row.Selector = Selector.new(parent, function(direction) owner:Cycle(row.Item.Key, direction) end)
    row.Slider = Slider.new(parent, function(value) owner:Adjust(row.Item.Key, value) end)
    return row
end

function CharacterCreation.new(owner)
    local self = setmetatable({}, CharacterCreation)
    self.Owner = owner
    self.Root = UI.Frame.new()
    self.Root.Name = 'CharacterCreation'
    self.Root.Visible = false
    self.Root.Overlay = true
    self.Root.ZIndex = 3
    self.Root.Parent = owner.Root

    self.Root.Size = LayoutVector.new(1, 0, 1, 0)
    self.Portrait = UI.Frame.new()
    self.Portrait.Name = 'PortraitOrbit'
    self.Portrait.Parent = self.Root
    self.Portrait.PointerDown:Connect(function(event)
        if event.ButtonName == 'Left' then
            self:BeginOrbit(event)
        end
    end)
    self.Portrait.PointerMove:Connect(function(event) self:MoveOrbit(event) end)
    self.Portrait.PointerUp:Connect(function(event)
        if event.ButtonName == 'Left' then
            self.Drag = nil
        end
    end)
    self.Panel = UI.Frame.new()
    self.Panel.Parent = self.Root
    self.Background = UI.Frame.new()
    self.Background.Size = LayoutVector.new(1, 0, 1, 0)
    self.Background.Parent = self.Panel
    self.Content = UI.Frame.new()
    self.Content.Size = LayoutVector.new(1, 0, 1, 0)
    self.Content.ZIndex = 1
    self.Content.Parent = self.Panel

    self.Header = Button.new('CharacterName', placeholder)
    self.Header.Root.Parent = self.Content
    self.Entry = UI.TextBox.new()
    self.Entry.Name = 'NameEntry'
    self.Entry.TextAlignH = Alignment.Center
    self.Entry.TextColor = Theme.Normal
    self.Entry.ZIndex = 2
    self.Entry.Parent = self.Content
    self.Entry.TextChanged:Connect(function() self:UpdateName() end)
    self.Entry.SelectionGained:Connect(function() self:UpdateName(true) end)
    self.Entry.SelectionLost:Connect(function() self:UpdateName(false) end)
    self.Entry.Submitted:Connect(function() self.Focus[if self.Page == 'Main' then 2 else 1]:Focus() end)
    self.Entry.PointerEnter:Connect(function() self.Header.Highlight.Visible = true end)
    self.Entry.PointerLeave:Connect(function() self.Header.Highlight.Visible = false end)
    self.Header.Activated:Connect(function() self.Entry:Focus() end)

    self.Description = CreateLabel(self.Content, false)
    self.Description.TextWrapped = true
    self.Description.TextAlignV = Alignment.Start
    self.Scroll = ScrollBar.new(self.Content, function(value) self:ScrollTo(value) end)
    self.Rows = {}
    for index = 1, pageSize do
        self.Rows[index] = CreateRow(self.Content, self)
    end

    self.Footer = Button.new('Return', 'Done')
    self.Footer.Root.Parent = self.Content
    self.Footer.Activated:Connect(function() self:Return() end)
    self.Alert = Confirmation.new(owner.Root)
    self.Alert.NegativeFirst = true
    self.Alert.Cancel.Label.Text = 'No'
    self.Alert.Confirmed:Connect(function() self:Resolve(true) end)
    self.Alert.Cancelled:Connect(function() self:Resolve(false) end)
    Services.UserInputService.PointerWheel:Connect(function(event)
        if self.Capture and not self.Alert.Capture and self.Scroll.Root.Visible then
            self:ScrollTo(self.Offset - math.sign(event.DeltaY))
        end
    end, self.Root)
    return self
end

function CharacterCreation:UpdateName(focused)
    if not self.Scale then
        return
    end

    local text = self.Entry.Text
    local editing = if focused == nil then Services.UIService:GetFocusedWidget() == self.Entry else focused
    local display = if text == '' then placeholder else text
    local size = self:Pixels(28)
    local width = Services.FontService:MeasureText(display, {TextSize = size}).X

    self.Header.Label.TextSize = math.max(1, math.floor(size * math.min(1, self:Pixels(404) / math.max(1, width))))
    self.Header.Label.Text = display
    self.Header.Label.Visible = text == '' and not editing
    self.Entry.TextSize = size
    local distance = math.min(self:Pixels(204), math.ceil(width / 2)) + self:Pixels(20)
    local center = self:Pixels(324)

    self.Left.Position = LayoutVector.new(0, center - distance - self:Pixels(35), 0, self:Pixels(75))
    self.Right.Position = LayoutVector.new(0, center + distance, 0, self:Pixels(75))
end

function CharacterCreation:Pixels(value)
    return math.round(value * self.Scale)
end

function CharacterCreation:Resize(width, height)
    self.Scale = math.min(width / 1160, height / 960)
    local function Pixels(n)
        return self:Pixels(n)
    end

    local w, h = Pixels(648), Pixels(828)
    local edge = Pixels(26) + w
    Artwork.Place(self.Portrait, edge, 0, width - edge, height)
    Artwork.Place(self.Panel, Pixels(26), math.floor((height - h) / 2), w, h)
    if self.Paper then
        self.Paper:Destroy()
        self.Left:Destroy()
        self.Right:Destroy()
    end

    self.Paper = UI.Frame.new()
    self.Paper.Size = LayoutVector.new(1, 0, 1, 0)
    self.Paper.Parent = self.Background
    Artwork.Panel(self.Paper, w, h, self.Scale)
    Artwork.Region(self.Paper, Theme.Separator, self.Scale, Pixels(135), Pixels(119), Pixels(380), Pixels(3))

    Button.ResizeFloating(self.Header, Pixels(28), self.Scale, Pixels(510))
    self.Header.Root.Position = LayoutVector.new(0, Pixels(69), 0, Pixels(51))
    Artwork.Place(self.Entry, Pixels(118), Pixels(48), Pixels(412), Pixels(60))
    self.Left = Artwork.Image(self.Content, Theme.TitleLeft, 0, 0, Pixels(64), Pixels(32))
    self.Right = Artwork.Image(self.Content, Theme.TitleRight, 0, 0, Pixels(64), Pixels(32))
    self.Left.ZIndex = 3
    self.Right.ZIndex = 3

    self.Description.TextSize = Pixels(28)
    Artwork.Place(self.Description, Pixels(74), Pixels(333), Pixels(500), Pixels(365))
    self.Scroll:Resize(Pixels(574), self.Scale)
    self.Scroll.Root.Position = LayoutVector.new(0, Pixels(554), 0, Pixels(122))
    Button.ResizeLong(self.Footer, Pixels(28), self.Scale)
    self.Footer.Root.Position = LayoutVector.new(0, Pixels(396), 0, Pixels(717))
    self:Refresh()
    self:Preview()
    if self.Alert.Capture then
        self.Alert:Resize(width, height)
    end
end

function CharacterCreation:BeginOrbit(event)
    if self.Capture and not self.Alert.Capture then
        self.Drag = {Id = event.DeviceId, X = event.LocalX, Angle = self.Orbit}
    end
end

function CharacterCreation:MoveOrbit(event)
    local drag = self.Drag
    if drag and drag.Id == event.DeviceId and not self.Alert.Capture then
        self.Orbit = (drag.Angle + (event.LocalX - drag.X) * math.pi / self:Pixels(420)) % (2 * math.pi)
        self:Preview()
    end
end

function CharacterCreation:Preview()
    local profile = assert(Appearance.Validate(Appearance.Encode(self.Values), self.Options))
    local _, height = UI.GetViewportSize()

    -- Keep the portrait centered in the space beside the fixed-aspect parchment.
    local offset = 11.5 * self.Scale * 960 / height

    profile.Race = self.Race
    profile.Sex = self.Sex
    -- A warm key above the camera, aimed at the portrait, short enough to leave the cell dark.
    local light = {
        Offset = Numidium.Vector3.new(offset + 4, -12, 7),
        Color = Numidium.Vector3.new(0.8, 0.63, 0.46),
        Radius = 108,
    }
    Services.CameraService:SetActorPreview(profile, offset, 30, -116, math.pi - math.atan(offset / 30), light, self.Orbit)
end

function CharacterCreation:LoadOptions()
    self.Options = Appearance.Options(self.Race, self.Sex, Services.RecordService)
    local race = Services.RecordService:GetRecord(Appearance.RaceId(self.Race))
    local preferred = if self.Sex == 'Male' then race.MaleHairId else race.FemaleHairId

    self.Description.Text = race.Description
    self.Values.Hair = 1
    self.Values.Eyes = 1
    for index, hair in self.Options.Hair do
        if hair.RecordId == preferred then
            self.Values.Hair = index
        end
    end
end

function CharacterCreation:Open()
    self.Owner.Modal = self
    self.Orbit = 0
    self.Values = table.clone(Appearance.Default)
    self.Race = 'Imperial'
    self.Sex = 'Male'
    self:LoadOptions()
    self.Entry.Text = ''
    self.Page = 'Main'
    self.Offset = 0
    self.History = {}
    self.Root.Visible = true
    self:Resize(UI.GetViewportSize())
    self.Capture = Services.UIService:CaptureInput(self.Root, {
        InitialFocus = self.Rows[1].Button.Root,
        CursorMode = Numidium.Enum.CursorMode.Free,
    })
end

function CharacterCreation:Close()
    if self.Capture then
        self.Drag = nil
        self.Pending = nil
        self.Alert:Close(false)
        self.Capture:Release()
        self.Capture = nil
        self.Root.Visible = false
        self.Owner.Modal = nil
        Services.CameraService:SetActorPreview(nil)
    end
end

local function Choice(text, page, label)
    return {Kind = 'Button', Text = text, Page = page, Label = label}
end

local function Toggle(label, value, key)
    return {Kind = 'Selector', Label = label, Text = value, Key = key}
end

local function Range(label, key, low, high)
    return {Kind = 'Slider', Label = label, Key = key, Minimum = low, Maximum = high}
end

local function AxisLabel(name)
    local text = string.gsub(name, ' %- ', ' ')
    return (string.gsub(text, ' / ', '/'))
end

function CharacterCreation:Items()
    local values = self.Values
    local hair = self.Options.Hair[values.Hair]
    local hairName = if hair then hair.Name else 'None'
    local page = self.Page

    if page == 'Main' then
        local eye = self.Options.Eyes[values.Eyes]
        return {
            Choice(self.Race, 'Race', 'Race'),
            Choice('Face', 'Face'),
            Choice(hairName, 'Hair', 'Hair'),
            Toggle('Eyes', if eye then eye.Name else 'None', 'Eyes'),
            Range('Age', 'Age', 18, 80),
            Range('Complexion', 'Shade', -5, 5),
        }
    elseif page == 'Race' then
        return {Toggle('Gender', self.Sex, 'Sex'), Toggle('Race', self.Race, 'Race')}
    elseif page == 'Hair' then
        return {
            Toggle('Hair', hairName, 'Hair'),
            Toggle('Hair color', Appearance.Colors[values.Color][1], 'Color'),
            Range('Hair length', 'Length', 0, 10),
        }
    elseif page == 'Face' then
        return {Choice('Shape', 'Shape'), Choice('Tone', 'Tone'), Choice('Random', 'Random'), Choice('Reset', 'Reset')}
    end

    local items = {}
    if self.Category then
        for _, index in self.Category.Axes do
            local axis = Appearance.Axes[index]
            local limit = if type(axis.Key) == 'number' then 40 else 5

            table.insert(items, Range(AxisLabel(axis.Name), axis.Key, -limit, limit))
        end
    else
        for _, category in Appearance[page] do
            table.insert(items, {Kind = 'Button', Text = category.Name, Page = 'Controls', Category = category})
        end
    end
    return items
end

function CharacterCreation:LayoutRow(row, item, index)
    row.Item = item
    row.Label.Visible = item ~= nil and item.Label ~= nil
    row.Button.Root.Visible = item ~= nil and item.Kind == 'Button'
    row.Selector.Root.Visible = item ~= nil and item.Kind == 'Selector'
    row.Slider.Root.Visible = item ~= nil and item.Kind == 'Slider'
    if not item then
        return
    end

    local width = self:Pixels(if self.Scroll.Root.Visible then 458 else 500)
    local left = self:Pixels(74)
    local y = self:Pixels(129 + (index - 1) * 93)
    local size = self:Pixels(28)

    if item.Label then
        row.Label.Text = item.Label
        row.Label.TextSize = self:Pixels(22)
        Artwork.Place(row.Label, left, y - self:Pixels(7), width, self:Pixels(38))
    end

    local control = row[item.Kind]
    if item.Kind == 'Button' then
        control.Label.Text = item.Text
        local measured = Services.FontService:MeasureText(item.Text, {TextSize = size}).X
        size = math.max(1, math.floor(size * math.min(1, (width - self:Pixels(40)) / math.max(1, measured))))

        local buttonWidth = Button.ResizeFloating(control, size, self.Scale)
        control.Root.Position = LayoutVector.new(0, left + math.round((width - buttonWidth) / 2), 0, y + self:Pixels(15))
    else
        if item.Kind == 'Selector' then
            control.Button.Label.Text = item.Text
        else
            control:SetRange(item.Minimum, item.Maximum, self.Values[item.Key] or 0)
        end

        control:Resize(width, self.Scale)
        control.Root.Position = LayoutVector.new(0, left - self:Pixels(10), 0, y + self:Pixels(19))
    end
    table.insert(self.Focus, control.Root)
end

function CharacterCreation:Refresh()
    local main = self.Page == 'Main'
    local items = self:Items()
    local maximum = math.max(0, #items - pageSize)

    self.Focus = if main then {self.Entry} else {}
    self:UpdateName()
    self.Description.Visible = self.Page == 'Race'
    self.Scroll.Root.Visible = maximum > 0
    self.Scroll:SetRange(0, maximum, self.Offset)
    self.Footer.Label.Text = if main then 'Done' else 'Return'
    self.Footer.ClickSound = if main then Theme.Sounds.Accept else Theme.Sounds.Cancel

    for index, row in self.Rows do
        self:LayoutRow(row, items[self.Offset + index], index)
    end
    table.insert(self.Focus, self.Footer.Root)
end

function CharacterCreation:ScrollTo(offset)
    local nextOffset = math.clamp(offset, 0, self.Scroll.Maximum)
    if self.Offset ~= nextOffset then
        self.Offset = nextOffset
        self:Refresh()
    end
end

function CharacterCreation:Select(item)
    if item.Page == 'Random' or item.Page == 'Reset' then
        self.Pending = item.Page
        self.Alert:Open(if self.Pending == 'Random' then 'Randomize face?' else 'Reset face?', 'Yes')
        return
    end

    table.insert(self.History, {
        Page = self.Page, Offset = self.Offset,
        Focus = table.find(self.Focus, Services.UIService:GetFocusedWidget()) or 1,
    })
    self.Page = item.Page
    self.Category = item.Category
    self.Offset = 0
    self:Refresh()
    self.Focus[1]:Focus()
end

function CharacterCreation:Return()
    local previous = table.remove(self.History)
    if previous then
        self.Page = previous.Page
        self.Offset = previous.Offset
        self.Category = nil
        self:Refresh()
        self.Focus[previous.Focus]:Focus()
        return
    end

    local name = string.match(self.Entry.Text, '^%s*(.-)%s*$')
    if name == '' or #name > 64 or string.find(name, '%c') or not utf8.len(name) then
        self.Pending = 'Name'
        self.Alert:Open(if name == '' then placeholder else 'Enter a valid name (up to 64 bytes).')
        return
    end

    self.Pending = 'Done'
    self.Alert:Open('Finish creating ' .. name .. '?', 'Yes')
end

function CharacterCreation:Resolve(accepted)
    local pending = self.Pending
    self.Pending = nil

    if pending == 'Name' then
        self.Entry:Focus()
    elseif accepted and pending == 'Done' then
        self.Owner.Request:FireServer('Create', self.Entry.Text, self.Race, self.Sex, Appearance.Encode(self.Values))
    elseif accepted and (pending == 'Random' or pending == 'Reset') then
        Appearance.ResetFace(self.Values, pending == 'Random')
        self:Preview()
    end
end

function CharacterCreation:Cycle(key, direction)
    if key == 'Sex' or key == 'Race' then
        if key == 'Sex' then
            self.Sex = if self.Sex == 'Male' then 'Female' else 'Male'
        else
            local races = Appearance.Races
            self.Race = races[(table.find(races, self.Race) - 1 + direction) % #races + 1]
        end
        self:LoadOptions()
    else
        local choices = if key == 'Color' then Appearance.Colors else self.Options[key]
        if #choices < 2 then
            return
        end

        self.Values[key] = (self.Values[key] - 1 + direction) % #choices + 1
    end
    self:Refresh()
    self:Preview()
end

function CharacterCreation:Adjust(key, value)
    self.Values[key] = value
    self:Preview()
end

function CharacterCreation:OnInput(key)
    if self.Alert.Capture then
        self.Alert:OnInput(key)
        return
    end

    local focus = Services.UIService:GetFocusedWidget()
    if focus == self.Entry and (key == 'Escape' or key == 'b') then
        self.Footer.Root:Focus()
    elseif key == 'Escape' or key == 'b' then
        if self.Page ~= 'Main' then
            self.Footer:FireActivated()
        end
    elseif key == 'start' then
        self.Footer:FireActivated()
    elseif key == 'Up' or key == 'dpup' or key == 'Down' or key == 'dpdown' or key == 'Tab' then
        local step = if key == 'Up' or key == 'dpup' then -1 else 1
        local index = table.find(self.Focus, focus) or 1

        if self.Scroll.Root.Visible and key ~= 'Tab' then
            if index == pageSize and step == 1 and self.Offset < self.Scroll.Maximum then
                self:ScrollTo(self.Offset + 1)
                return
            elseif index == 1 and step == -1 and self.Offset > 0 then
                self:ScrollTo(self.Offset - 1)
                return
            end
        end
        self.Focus[(index - 1 + step) % #self.Focus + 1]:Focus()
    end
end

return table.freeze(CharacterCreation)
