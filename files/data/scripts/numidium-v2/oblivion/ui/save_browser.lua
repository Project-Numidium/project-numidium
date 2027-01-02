local UI = Numidium.UI
local Alignment = Numidium.Enum.Alignment
local LayoutVector = UI.LayoutVector
local Services = Numidium.Services
local Save = Services.SaveService
local Localize = Services.L10NService.GetContext('LuaV2Title')
local Session = require('scripts.numidium-v2.oblivion.session')
local Artwork = require('scripts.numidium-v2.oblivion.ui.components.artwork')
local Button = require('scripts.numidium-v2.oblivion.ui.components.button')
local ScrollBar = require('scripts.numidium-v2.oblivion.ui.components.scroll_bar')
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')

local Browser = {}
Browser.__index = Browser
local capacity = 6

local function Label(parent, name)
    local label = UI.TextLabel.new()
    label.Name = name
    label.TextColor = Theme.Normal
    label.TextAlignH = Alignment.Start
    label.TextAlignV = Alignment.Center
    label.ZIndex = 2
    label.Parent = parent
    return label
end

local function Fit(label, text, size, width)
    local measured = Services.FontService:MeasureText(text, {TextSize = size, Font = label.Font}).X
    label.Text = text
    label.TextSize = math.max(1, math.floor(size * math.min(1, width / math.max(1, measured))))
end

local function Time(seconds)
    return string.format('%02d:%02d:%02d', math.floor(seconds / 3600), math.floor(seconds / 60) % 60, seconds % 60)
end

function Browser.new(menu)
    local self = setmetatable({}, Browser)
    self.Menu = menu
    self.Root = UI.Frame.new()
    self.Root.Name = 'SaveBrowser'
    self.Root.Visible = false
    self.Root.Overlay = true
    self.Root.ZIndex = 3
    self.Root.Parent = menu.Owner.Root

    self.Background = UI.Frame.new()
    self.Background.Size = LayoutVector.new(1, 0, 1, 0)
    self.Background.Parent = self.Root
    self.Hint = Label(self.Root, 'SaveHint')
    self.Hint.Font = Theme.GetSmallFont()
    self.Hint.TextAlignH = Alignment.Center
    self.Picker = Button.new('WorldPicker', '')
    self.Picker.Root.Parent = self.Root
    self.Picker.Activated:Connect(function() self:TogglePicker() end)
    self.ReturnButton = Button.new('Return', Localize('PauseReturn'))
    self.ReturnButton.ClickSound = Theme.Sounds.Cancel
    self.ReturnButton.Root.Parent = self.Root
    self.ReturnButton.Activated:Connect(function() self:Close() end)

    self.Image = UI.ImageLabel.new()
    self.Image.Name = 'SaveScreenshot'
    self.Image.Parent = self.Root
    self.Placeholder = Label(self.Root, 'NoSavePreview')
    self.Placeholder.TextAlignH = Alignment.Center
    self.Placeholder.Text = Localize('NoSavePreview')
    self.Details = {}
    for index = 1, 5 do
        self.Details[index] = Label(self.Root, 'SaveDetail' .. index)
    end

    self.Empty = Label(self.Root, 'NoSavedGames')
    self.List = UI.Frame.new()
    self.List.Parent = self.Root
    self.Drop = UI.Frame.new()
    self.Drop.Parent = self.List
    self.Rows = {}
    for index = 1, capacity do
        local row = Button.new('SaveRow' .. index, '')
        row.Root.Parent = self.List
        row.Label.TextAlignH = Alignment.Start
        row.Time = Label(row.Root, 'PlayTime')
        row.Activated:Connect(function(event) self:Activate(index, event) end)
        row.Root.PointerEnter:Connect(function() self:Preview(index) end)
        row.Root.SelectionGained:Connect(function() self:Preview(index) end)
        self.Rows[index] = row
    end

    self.Scroll = ScrollBar.new(self.List, function(offset) self:ScrollTo(offset) end)
    Services.UserInputService.PointerWheel:Connect(function(event)
        if self.Capture then
            self.Scroll:SetValue(self.Offset - math.sign(event.DeltaY))
        end
    end, self.Root)
    return self
end

function Browser:Resize(width, height)
    local scale = math.min(width / 1140, height / 730)
    local function Pixels(value)
        return math.max(1, math.round(value * scale))
    end
    local w, h = Pixels(1110), Pixels(706)

    self.Scale = scale
    self.Pixels = Pixels
    self.Root.Size = LayoutVector.new(0, w, 0, h)
    self.Root.Position = LayoutVector.new(0.5, -math.floor(w / 2), 0.5, -math.floor(h / 2))
    if self.Paper then
        self.Paper:Destroy()
        self.DropPaper:Destroy()
    end

    self.Paper = UI.Frame.new()
    self.Paper.Size = LayoutVector.new(1, 0, 1, 0)
    self.Paper.Parent = self.Background
    Artwork.Panel(self.Paper, w, h, scale)
    Artwork.Image(self.Paper, Theme.SaveFold, Pixels(525), Pixels(46), Pixels(64), Pixels(614))
    local lines = Artwork.Image(self.Paper, Theme.SaveLines, Pixels(48), Pixels(133), Pixels(436), Pixels(502))
    lines.UVOffset = Numidium.Vector2.new(0, 0.059)
    lines.UVSize = Numidium.Vector2.new(0.68, 0.807)
    local frame = Artwork.Image(self.Paper, Theme.SaveFrame, Pixels(583), Pixels(136), Pixels(460), Pixels(260))
    frame.UVSize = Numidium.Vector2.new(0.77, 0.88)
    Artwork.Place(self.Hint, Pixels(48), Pixels(49), Pixels(1014), Pixels(32))
    Fit(self.Hint, Localize(if self.Saving then 'ChooseSave' else 'ChooseLoad'), Pixels(22), Pixels(1000))
    Button.ResizeTopic(self.Picker, Pixels(27), scale, Pixels(428), Pixels(52))
    Artwork.Place(self.Picker.Root, Pixels(57), Pixels(82), Pixels(428), Pixels(52))
    if not self.Saving then
        local field = UI.Frame.new()
        Artwork.Place(field, Pixels(57), Pixels(82), Pixels(428), Pixels(52))
        field.Parent = self.Paper
        Artwork.Focus(field, Pixels(428), Pixels(52), scale)
    end
    Artwork.Place(self.Picker.Label, Pixels(8), 0, Pixels(350), Pixels(52))
    Fit(self.Picker.Label, Localize('World') .. ' - ' .. self.World.Name, Pixels(26), Pixels(348))
    self.Picker.SetEnabled(not self.Saving)
    self.Picker.Root.Selectable = not self.Saving
    if self.Arrow then
        self.Arrow:Destroy()
    end
    self.Arrow = Artwork.Image(self.Picker.Root, Theme.Dialogue.Down, Pixels(367), Pixels(6), Pixels(40), Pixels(40))
    self.Arrow.ZIndex = 2
    self.Arrow.Visible = not self.Saving
    Button.ResizeLong(self.ReturnButton, Pixels(28), scale)
    Artwork.Place(self.ReturnButton.Root, Pixels(857), Pixels(602), Pixels(177), Pixels(44))
    Artwork.Place(self.Placeholder, Pixels(588), Pixels(141), Pixels(450), Pixels(250))
    self.Placeholder.TextSize = Pixels(24)
    for index, detail in self.Details do
        Artwork.Place(detail, Pixels(586), Pixels(415 + (index - 1) * 31), Pixels(456), Pixels(34))
    end

    Artwork.Place(self.Empty, Pixels(68), Pixels(152), Pixels(420), Pixels(76))
    self.Empty.TextSize = Pixels(23)
    self.Empty.TextWrapped = true
    Artwork.Place(self.List, Pixels(54), Pixels(133), Pixels(460), Pixels(504))
    Artwork.Place(self.Drop, 0, 0, Pixels(458), Pixels(504))
    self.DropPaper = UI.Frame.new()
    self.DropPaper.Size = LayoutVector.new(1, 0, 1, 0)
    self.DropPaper.Parent = self.Drop
    Artwork.Focus(self.DropPaper, Pixels(458), Pixels(504), scale)
    for index, row in self.Rows do
        Button.ResizeTopic(row, Pixels(28), scale, Pixels(418), Pixels(82))
        Artwork.Place(row.Root, Pixels(4), Pixels(4 + (index - 1) * 82), Pixels(418), Pixels(82))
        Artwork.Place(row.Time, Pixels(14), Pixels(39), Pixels(390), Pixels(32))
    end
    self.Scroll:Resize(Pixels(474), scale)
    self.Scroll.Root.Position = LayoutVector.new(0, Pixels(429), 0, Pixels(12))
    self.Previewed = nil
    self:ScrollTo(self.Offset)
end

function Browser:Preview(index)
    if self.Picking then
        return
    end

    local slot = self.Slots[self.Offset + index]
    if self.Previewed == slot and slot then
        return
    end

    self.Previewed = slot
    local metadata = slot and slot.Metadata
    local image = slot and slot.HasScreenshot and Save:GetWorldScreenshot(slot.WorldId, slot.CharacterId, slot.Id)
    local pixels = self.Pixels

    self.Image.Visible = not not image
    self.Image.Source = image or nil
    self.Placeholder.Visible = metadata ~= nil and not image
    if image then
        local factor = math.min(450 / image.Width, 250 / image.Height)
        local w, h = image.Width * factor, image.Height * factor

        Artwork.Place(self.Image, pixels(813 - w / 2), pixels(266 - h / 2), pixels(w), pixels(h))
    end

    local lines = {}
    if metadata then
        lines = {
            metadata.PlayerName,
            Localize('SaveLevel') .. ' ' .. metadata.Level,
            metadata.CellName,
            Localize('SaveDay') .. ' ' .. Session.Date(metadata.TimePlayed).DaysPassed,
            slot.TimestampText or '',
        }
    end
    for i, detail in self.Details do
        Fit(detail, lines[i] or '', pixels(28), pixels(454))
    end
end

function Browser:ScrollTo(offset)
    local entries = if self.Picking then self.Worlds else self.Slots
    local pixels = self.Pixels
    local maximum = math.max(0, #entries - capacity)

    self.Scroll:SetRange(0, maximum, offset)
    self.Scroll.Root.Visible = maximum > 0
    self.Offset = self.Scroll.Value
    self.Drop.Visible = self.Picking
    self.Arrow.Source = if self.Picking then Theme.Dialogue.Up.Source else Theme.Dialogue.Down.Source
    self.Empty.Visible = #entries == 0
    self.Empty.Text = Localize(if self.World.Status ~= '' then 'MPContentMismatch' else 'NoSavedGames')
    local selected = 1
    for index, row in self.Rows do
        local entry = entries[self.Offset + index]
        row.Root.Visible = entry ~= nil
        if entry then
            local metadata = entry.Metadata
            local name = entry.Name or entry.Description or Localize('LatestWorld')
            local level = if metadata then ' - ' .. Localize('SaveLevel') .. ' ' .. metadata.Level else ''

            Fit(row.Label, name .. level, pixels(28), pixels(389))
            Artwork.Place(row.Label, pixels(14), 0, pixels(390), pixels(if metadata then 46 else 80))
            row.Time.Visible = metadata ~= nil
            if metadata then
                Fit(row.Time, Localize('PlayTime') .. ': ' .. Time(math.floor(metadata.TimePlayed)), pixels(26), pixels(389))
            end
            if row.Hovered or row.Focused then
                selected = index
            end
        end
    end
    self:Preview(selected)
end

function Browser:TogglePicker()
    self.Picking = not self.Picking
    if self.Picking then
        self.PreviousOffset = self.Offset
        self:ScrollTo(table.find(self.Worlds, self.World) - 1)
        self.Rows[table.find(self.Worlds, self.World) - self.Offset].Root:Focus()
    else
        self:ScrollTo(self.PreviousOffset)
        self.Picker.Root:Focus()
    end
end

function Browser:Close()
    if self.Capture then
        self.Capture:Release()
        self.Capture = nil
    end
    self.Root.Visible = false
    self.Image.Source = nil
    self.Previewed = nil
end

function Browser:Open(world, offset)
    self.Menu.Owner.Modal = self
    self.Picking = false
    self.World = world
    self.Offset = offset or 0
    self:Resize(UI.GetViewportSize())
    self.Root.Visible = true
    self.Root:BringToFront()
    local initial = if #self.Slots > 0 then self.Rows[1] elseif self.Saving then self.ReturnButton else self.Picker

    self.Capture = Services.UIService:CaptureInput(self.Root, {
        InitialFocus = initial.Root,
        CursorMode = Numidium.Enum.CursorMode.Free,
    })
end

function Browser:Activate(index, event)
    local position = self.Offset + index
    if self.Picking then
        local world = self.Worlds[position]
        self:Close()
        self.SelectWorld(world)
    else
        local slot = self.Slots[position]
        if event and event.Shift then
            self:Delete(slot)
        else
            self:Close()
            self.Accept(slot)
        end
    end
end

function Browser:Delete(slot)
    if not slot.Id then
        return
    end

    self:Close()
    local function Resume()
        self.SelectWorld(self.World, self.Offset)
    end

    local function Remove()
        local success = Save:DeleteSnapshot(slot.WorldId, slot.CharacterId, slot.Id)
        if success then
            Resume()
        else
            self.Menu:Prompt(Localize('SaveDeleteFailed'), nil, Resume)
        end
    end

    self.Menu:Prompt(Localize('DeleteSavePrompt') .. ' ' .. slot.Description, Localize('DeleteSave'), Remove, nil, Resume)
end

function Browser:OnInput(key)
    if key == 'Escape' or key == 'b' or key == 'start' then
        if self.Picking then
            self:TogglePicker()
        else
            self.ReturnButton:FireActivated()
        end
        return
    end

    local up = key == 'Up' or key == 'dpup'
    local step = if up then -1 else 1
    local count = #(if self.Picking then self.Worlds else self.Slots)
    local last = math.min(count, capacity)

    for index, row in self.Rows do
        if row.Focused then
            if key == 'Delete' and not self.Picking then
                self:Delete(self.Slots[self.Offset + index])
                return
            end
            if not up and key ~= 'Down' and key ~= 'dpdown' and key ~= 'Tab' then
                return
            end
            if index + step >= 1 and index + step <= last then
                self.Rows[index + step].Root:Focus()
            elseif self.Offset + index + step >= 1 and self.Offset + index + step <= count then
                self:ScrollTo(self.Offset + step)
            elseif self.Picking or (up and not self.Saving) then
                self.Picker.Root:Focus()
            else
                self.ReturnButton.Root:Focus()
            end
            return
        end
    end
    if up or key == 'Down' or key == 'dpdown' or key == 'Tab' then
        if self.ReturnButton.Focused and not up and not self.Saving then
            self.Picker.Root:Focus()
        elseif self.Picker.Focused and up then
            self.ReturnButton.Root:Focus()
        elseif last > 0 then
            self.Rows[if up then last else 1].Root:Focus()
        else
            self.ReturnButton.Root:Focus()
        end
    end
end

return table.freeze(Browser)
