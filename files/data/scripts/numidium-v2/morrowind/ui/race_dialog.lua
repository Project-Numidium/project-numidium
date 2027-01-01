local UI = Numidium.UI
local Enum = Numidium.Enum
local LayoutVector = UI.LayoutVector
local MorrowindUI = UI.Morrowind
local Services = Numidium.Services
local CharacterService = Numidium.MorrowindServices.CharacterService
local L10NService = Services.L10NService
local LocalizeInterface = L10NService.GetContext('Interface')
local Layout = require('scripts.numidium-v2.ui.layout')
local Button = require('scripts.numidium-v2.ui.components.button')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local Textures = require('scripts.numidium-v2.morrowind.ui.components.textures')

local arrows = Textures.ScrollTextures.Horizontal
local fill = LayoutVector.new(1, 0, 1, 0)
local borderInset = UI.Insets.new(2, 2, 2, 2)
local rowHeight = 18

local RaceDialog = {}
RaceDialog.__index = RaceDialog

local function CreateLabel(parent, text, heading)
    local label = MorrowindUI.Label.new(parent, text, LayoutVector.new(1, 0, 0, rowHeight))
    label.TextAlignH = Enum.Alignment.Start
    label.TextAlignV = Enum.Alignment.Center

    if heading then
        label.TextColor = MorrowindUI.Constants.TextColor
    end

    return label
end

local function CreateArrow(parent, texture, onActivated)
    local button = Button.new()
    button.Root.Size = LayoutVector.new(0, 14, 0, 14)
    button.Root.Parent = parent

    local frame = MorrowindUI.Box.new(button.Root, fill)
    Image.new(Layout.Cell(frame, borderInset), texture, fill)

    button.Activated:Connect(function()
        Services.SoundService.playSound('Menu Click')
        onActivated()
    end)
end

local function CreateSelector(parent, caption, onChange)
    local row = Layout.Row(parent)
    row.Size = LayoutVector.new(1, 0, 0, 22)
    row.FlexAlignItems = Enum.Alignment.Center

    CreateArrow(row, arrows.Back, function() onChange(-1) end)

    local label = CreateLabel(row, caption, true)
    label.Size = LayoutVector.new(0, 0, 1, 0)
    label.FlexGrow = 1
    label.TextAlignH = Enum.Alignment.Center

    CreateArrow(row, arrows.Forward, function() onChange(1) end)

    return row
end

function RaceDialog.new(submit)
    local self = setmetatable({}, RaceDialog)
    self.Submit = submit
    self.RaceButtons = {}
    self.Modal = MorrowindUI.MessageModal.new(UI.Root, {
        Width = 640,
        Height = 432,
        DimBackground = false,
        ZIndex = 58,
    })
    self.Modal.Root.Name = 'RaceDialog'

    local body = Layout.Column(self.Modal.Content, 6, UI.Insets.new(8, 14, 8, 6))
    local columns = Layout.Row(body, 14)
    columns.Size = LayoutVector.new(1, 0, 0, 0)
    columns.FlexGrow = 1

    self:CreateAppearance(columns)
    self:CreateRaceList(columns)
    self.Angle = .6
    self:SetRotation(self.Angle)
    self.Preview:SetAngle((self.Angle - .5) * 2 * math.pi)
    self:CreateActions(body)
    self:ConnectInputs()

    local selected = self.RaceButtons[self.Race.Id].Root
    self.Modal.Open(selected)
    self.List.Reveal(selected)

    return self
end

function RaceDialog:CreateAppearance(parent)
    local column = Layout.Column(parent, 4)
    column.Size = LayoutVector.new(.39, 0, 1, 0)

    CreateLabel(column, L10NService:GetGameString('sRaceMenu1', 'Appearance'), true)

    local frame = MorrowindUI.Box.new(column, LayoutVector.new(1, 0, 0, 0))
    frame.FlexGrow = 1
    frame.MaxHeight = 220

    local preview, texture = CharacterService:CreateHeadPreview()
    self.Preview = preview

    local image = Image.new(Layout.Cell(frame, borderInset), texture, fill)
    image.Name = 'HeadPreview'

    local sliderRow = Layout.Cell(column, UI.Insets.new(0, 6, 0, 6))
    sliderRow.Size = LayoutVector.new(1, 0, 0, 26)

    local rotation = MorrowindUI.Slider.new()
    rotation.Root.Size = LayoutVector.new(1, 0, 0, 14)
    rotation.Root.Parent = sliderRow
    rotation.Step = 0
    self.Rotation = rotation

    Services.RunService.PreRender:Connect(function(dt)
        self:UpdateRotation(dt)
    end, self.Modal.Root)
    image.PointerWheel:Connect(function(event)
        self:SetRotation(rotation.Value - math.sign(event.DeltaY) * .05)
    end)
    image.PointerDown:Connect(function(event)
        if event.ButtonName == 'Left' then
            self.DragStart = event.LocalX
            self.DragAngle = rotation.Value
        end
    end)
    image.PointerMove:Connect(function(event)
        if self.DragStart and image.AbsoluteSize.X > 0 then
            self:SetRotation((self.DragAngle + (event.LocalX - self.DragStart) / image.AbsoluteSize.X) % 1)
        end
    end)
    image.PointerUp:Connect(function() self.DragStart = nil end)
    image.InputCancelled:Connect(function() self.DragStart = nil end)

    local selectors = Layout.Column(column)
    selectors.Size = LayoutVector.new(1, 0, 0, 66)

    self.SexRow = CreateSelector(selectors, L10NService:GetGameString('sRaceMenu2', 'Change Sex'),
        function() self:ChangeSex() end)
    self.FaceRow = CreateSelector(selectors, L10NService:GetGameString('sRaceMenu3', 'Change Face'),
        function(step) self:ChangeFace(step) end)
    self.HairRow = CreateSelector(selectors, L10NService:GetGameString('sRaceMenu4', 'Change Hair'),
        function(step) self:ChangeHair(step) end)
end

function RaceDialog:SetRotation(value)
    self.Rotation.Value = math.clamp(value, 0, 1)
end

function RaceDialog:UpdateRotation(dt)
    -- The slider ends meet behind the head. Take the short arc across that seam.
    local target = self.Rotation.Value

    if target == self.Angle then
        return
    end

    local delta = (target - self.Angle + .5) % 1 - .5

    if math.abs(delta) < .0001 then
        self.Angle = target
    else
        self.Angle = (self.Angle + delta * (1 - math.exp(-40 * dt))) % 1
    end

    self.Preview:SetAngle((self.Angle - .5) * 2 * math.pi)
end

function RaceDialog:CreateRaceList(parent)
    local column = Layout.Column(parent)
    column.Size = LayoutVector.new(0, 0, 1, 0)
    column.FlexGrow = 1

    CreateLabel(column, L10NService:GetGameString('sRaceMenu5', 'Race'), true)

    local details = Layout.Row(column, 10)
    details.Size = LayoutVector.new(1, 0, 0, 8 * rowHeight + 4)

    local frame = MorrowindUI.Box.new(details, LayoutVector.new(.44, 0, 1, 0))
    self.List = MorrowindUI.ScrollPanel.new({WheelStep = rowHeight * 3})
    self.List.Root.Parent = Layout.Cell(frame, borderInset)

    local items = Layout.Column(self.List.Content)
    local races = CharacterService:GetRaces()
    local current = CharacterService:GetAppearance()
    local selected
    local count = 0

    table.sort(races, function(left, right) return left.Name < right.Name end)

    for _, race in ipairs(races) do
        if #race.Male.Heads == 0 and #race.Female.Heads == 0 then
            continue
        end

        local item = MorrowindUI.ListItem.new()
        item.Label.Text = race.Name
        item.Root.Size = LayoutVector.new(1, 0, 0, rowHeight)
        item.Root.Parent = items

        item.Activated:Connect(function(event)
            self:SelectRace(race)

            if event.Clicks == 2 or event.ScanCodeName == 'Return' or event.ScanCodeName == 'Keypad Enter' then
                self:Finish(1)
            end
        end)
        self.List.RevealOnFocus(item.Root)

        self.RaceButtons[race.Id] = item
        count += 1

        if not selected or race.Id == current.Race then
            selected = race
        end
    end

    self.List.Content.Size = LayoutVector.new(1, 0, 0, count * rowHeight)

    local skills = Layout.Column(details)
    skills.Size = LayoutVector.new(0, 0, 1, 0)
    skills.FlexGrow = 1

    CreateLabel(skills, L10NService:GetGameString('sBonusSkillTitle', 'Skill Bonus'), true)

    self.Bonuses = Layout.Column(skills)
    self.Bonuses.Size = LayoutVector.new(1, 0, 0, 7 * rowHeight)

    local specials = Layout.Column(column, 2, UI.Insets.new(0, 16, 0, 0))
    specials.Size = LayoutVector.new(1, 0, 0, 0)
    specials.FlexGrow = 1

    CreateLabel(specials, L10NService:GetGameString('sRaceMenu7', 'Specials'), true)

    self.Specials = MorrowindUI.ScrollPanel.new()
    self.Specials.Root.Size = LayoutVector.new(1, 0, 0, 0)
    self.Specials.Root.FlexGrow = 1
    self.Specials.Root.Parent = specials

    assert(selected, 'No playable race has an available head')
    self.Female = current.Female
    self:SelectRace(selected, current)
end

function RaceDialog:SelectRace(race, current)
    if self.Race == race then
        return
    end

    if self.Race then
        self.RaceButtons[self.Race.Id].SetSelected(false)
        self.SkillRows:Destroy()
        self.SpecialRows:Destroy()
    end

    self.Race = race
    self.RaceButtons[race.Id].SetSelected(true)
    self.SkillRows = Layout.Column(self.Bonuses)

    for _, bonus in ipairs(race.SkillBonuses) do
        local row = Layout.Row(self.SkillRows)
        row.Size = LayoutVector.new(1, 0, 0, rowHeight)

        local name = CreateLabel(row, bonus.Name)
        name.Size = LayoutVector.new(0, 0, 1, 0)
        name.FlexGrow = 1

        local value = CreateLabel(row, tostring(bonus.Bonus))
        value.Size = LayoutVector.new(0, 32, 1, 0)
        value.TextAlignH = Enum.Alignment.End
    end

    self.SpecialRows = Layout.Column(self.Specials.Content)
    self.Specials.Content.Size = LayoutVector.new(1, 0, 0, #race.Specials * rowHeight)
    self.Specials.SetPosition(0, 0)

    for _, name in ipairs(race.Specials) do
        CreateLabel(self.SpecialRows, name)
    end

    self.SexRow.Enabled = #race.Male.Heads > 0 and #race.Female.Heads > 0

    if not self.SexRow.Enabled then
        self.Female = #race.Female.Heads > 0
    end

    self:SelectParts(current)
end

function RaceDialog:SelectParts(current)
    self.Parts = if self.Female then self.Race.Female else self.Race.Male
    self.FaceIndex = if current then table.find(self.Parts.Heads, current.Head) or 1 else 1
    self.HairIndex = if current then table.find(self.Parts.Hairs, current.Hair) or 1 else 1
    self.FaceRow.Enabled = #self.Parts.Heads > 1
    self.HairRow.Enabled = #self.Parts.Hairs > 1

    self:UpdatePreview()
end

function RaceDialog:ChangeSex()
    if self.SexRow.Enabled then
        self.Female = not self.Female
        self:SelectParts()
    end
end

function RaceDialog:ChangeFace(step)
    if self.FaceRow.Enabled then
        self.FaceIndex = (self.FaceIndex - 1 + step) % #self.Parts.Heads + 1
        self:UpdatePreview()
    end
end

function RaceDialog:ChangeHair(step)
    if self.HairRow.Enabled then
        self.HairIndex = (self.HairIndex - 1 + step) % #self.Parts.Hairs + 1
        self:UpdatePreview()
    end
end

function RaceDialog:UpdatePreview()
    self.Head = self.Parts.Heads[self.FaceIndex]
    self.Hair = self.Parts.Hairs[self.HairIndex] or ''

    local success, reason = pcall(function()
        self.Preview:SetAppearance(self.Race.Id, self.Female, self.Head, self.Hair)
    end)

    if not success then
        print('Could not render head preview', reason)
    end
end

function RaceDialog:CreateActions(parent)
    local actions = Layout.Row(parent, 6)
    actions.Size = LayoutVector.new(1, 0, 0, 24)
    actions.FlexJustifyContent = Enum.Justification.End

    local back = MorrowindUI.Button.new({FitWidthToContent = true})
    back.Label.Text = LocalizeInterface('Back')
    back.Root.MinWidth = 58
    back.Root.Size = LayoutVector.new(0, 0, 1, 0)
    back.Root.Parent = actions

    local confirm = MorrowindUI.Button.new({FitWidthToContent = true})
    confirm.Label.Text = L10NService:GetGameString('sOK', 'OK')
    confirm.Root.MinWidth = 48
    confirm.Root.Size = LayoutVector.new(0, 0, 1, 0)
    confirm.Root.Parent = actions

    back.Activated:Connect(function() self:Finish(2) end)
    confirm.Activated:Connect(function() self:Finish(1) end)
end

function RaceDialog:ConnectInputs()
    Services.UserInputService.KeyDown:Connect(function(event)
        if event.ScanCodeName == 'Escape' then
            self:Finish(2)
        end
    end, self.Modal.Root)

    Services.UserInputService.GamepadButtonDown:Connect(function(event)
        local button = event.ButtonName

        if button == 'b' then
            self:Finish(2)
        elseif button == 'x' then
            self:Finish(1)
        elseif button == 'y' then
            self:ChangeSex()
        elseif button == 'leftshoulder' then
            self:ChangeHair(1)
        elseif button == 'rightshoulder' then
            self:ChangeFace(1)
        end
    end, self.Modal.Root)
end

function RaceDialog:Finish(choice)
    local sex = if self.Female then 'Female' else 'Male'
    self.Submit(choice, {self.Race.Id, sex, self.Head, self.Hair})
end

function RaceDialog:Destroy()
    self.Modal.Close()
    self.Modal.Root:Destroy()
    self.Preview:Destroy()
end

return table.freeze(RaceDialog)
