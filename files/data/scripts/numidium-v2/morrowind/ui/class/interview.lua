local UI = Numidium.UI
local MorrowindUI = UI.Morrowind
local LayoutVector = UI.LayoutVector
local Alignment = Numidium.Enum.Alignment
local Services = Numidium.Services
local L10NService = Services.L10NService
local SoundService = Services.SoundService
local Layout = require('scripts.numidium-v2.ui.layout')
local Picker = require('scripts.numidium-v2.morrowind.ui.class.picker')
local Generation = require('scripts.numidium-v2.morrowind.ui.class.generation')

local Interview = {}
Interview.__index = Interview

function Interview.new(questions, submit, onBack, speaker)
    local self = setmetatable({}, Interview)
    self.Questions = questions
    self.Generation = Generation.new()
    self.Submit = submit
    self.OnBack = onBack
    self.Speaker = speaker

    self:ShowNextQuestion()
    return self
end

function Interview:ClosePage()
    if self.Voice then
        SoundService.StopVoice(self.Speaker)
        self.Voice = nil
    end

    if self.Window then
        self.Window:Destroy()
        self.Window = nil
    end
end

local function CreateText(parent, text, alignment)
    local label = MorrowindUI.Label.new()
    label.Text = text
    label.TextWrapped = true
    label.TextColor = MorrowindUI.Constants.TextColor
    label.TextAlignH = alignment
    label.FitHeightToContent = true
    label.Size = LayoutVector.new(1, 0, 0, 0)
    label.Parent = parent

    return label
end

function Interview:ShowNextQuestion()
    local question = self.Generation:NextQuestion(self.Questions)

    if not question then
        self:ShowResult()
        return
    end

    local viewport = UI.Root.AbsoluteSize
    local width = math.max(1, math.min(500, viewport.X - 24))
    local column = Layout.Column(nil, 6)

    column.Size = LayoutVector.new(0, width, 0, 0)
    column.FitHeightToContent = true

    self.Prompt = CreateText(column, question.Text, Alignment.Start)
    self.Buttons = {}

    local answers = Layout.Column(column, 6, UI.Insets.new(0, 12, 0, 0))
    answers.FitHeightToContent = true

    for index, answer in ipairs(self.Generation.Answers) do
        self:CreateAnswer(answers, index, answer.Text)
    end

    local height = column.AbsoluteSize.Y
    self.Window = Picker.new('ClassQuestion', width + 24, height + 24)

    if height + 24 > viewport.Y then
        local scroll = MorrowindUI.ScrollPanel.new()
        scroll.Root.Parent = self.Window.Body
        scroll.Content.FitHeightToContent = true

        column.Size = LayoutVector.new(1, 0, 0, 0)
        column.Parent = scroll.Content

        for _, button in ipairs(self.Buttons) do
            scroll.RevealOnFocus(button.Root)
        end
    else
        column.Parent = self.Window.Body
    end

    self.Window.Modal.Open(self.Buttons[1].Root)
    self.Voice = question.Voice
    SoundService.PlayVoice(self.Voice, self.Speaker)
end

function Interview:CreateAnswer(parent, index, caption)
    local button = MorrowindUI.Button.new()
    button.Label.Text = caption
    button.Label.TextWrapped = true
    button.Label.Size = LayoutVector.new(1, -16, 1, 0)
    button.Label.GridJustifySelf = Alignment.Center

    button.Root.Name = 'Answer' .. index
    button.Root.Size = LayoutVector.new(1, 0, 0, 0)
    button.Root.FitHeightToContent = true
    button.Root.MinHeight = 24
    button.Root.Parent = parent

    self.Buttons[index] = button
    button.Activated:Connect(function() self:Answer(index) end)
    self:ConnectNavigation(button, index)
end

function Interview:ConnectNavigation(button, index)
    button.Root.KeyDown:Connect(function(event) self:Navigate(index, event.ScanCodeName) end)
    button.Root.GamepadButtonDown:Connect(function(event) self:Navigate(index, event.ButtonName) end)
end

function Interview:Navigate(index, key)
    if self.AcceptButton then
        if key == 'Left' or key == 'dpleft' then
            self.BackButton.Root:Focus()
        elseif (key == 'Right' or key == 'dpright') and self.AcceptButton.Root.Enabled then
            self.AcceptButton.Root:Focus()
        end
    elseif key == 'Up' or key == 'dpup' then
        self.Buttons[(index - 2) % #self.Buttons + 1].Root:Focus()
    elseif key == 'Down' or key == 'dpdown' then
        self.Buttons[index % #self.Buttons + 1].Root:Focus()
    end
end

function Interview:Answer(index)
    self.Generation:Choose(index)
    self:ClosePage()
    self:ShowNextQuestion()
end

function Interview:ShowResult()
    local id = self.Generation:GetClassId()
    local record = Numidium.Morrowind.Records.Classes:Get(id)
    local name = if record and record.IsPlayable then record.Name else nil

    local reflect = L10NService:GetGameString('sMessageQuestionAnswer1', 'Your personality and past reflect a:')
    local accept = L10NService:GetGameString('sMessageQuestionAnswer2', 'Accept this Class')
    local again = L10NService:GetGameString('sMessageQuestionAnswer3', 'Choose Another Class')

    local actions = Layout.Row(nil, 6)
    actions.Size = LayoutVector.new(0, 0, 0, 24)
    actions.FitWidthToContent = true
    actions.FlexAlignSelf = Alignment.Center

    self.BackButton = Picker.CreateButton(actions, again, 0, self.OnBack)
    self.AcceptButton = Picker.CreateButton(actions, accept, 0, function() self.Submit(1, {id}) end)
    self.AcceptButton.SetEnabled(name ~= nil)

    self:ConnectNavigation(self.BackButton)
    self:ConnectNavigation(self.AcceptButton)

    local width = math.max(265, actions.AbsoluteSize.X)
    local column = Layout.Column(nil, 8)

    column.Size = LayoutVector.new(0, width, 0, 0)
    column.FitHeightToContent = true
    column.FlexAlignItems = Alignment.Center

    self.Artwork = Picker.CreateArtwork(column, LayoutVector.new(0, 265, 0, 138))
    self.Artwork.Source = Picker.GetArtworkPath(id)

    CreateText(column, reflect, Alignment.Center)
    self.ClassName = CreateText(column, name or id, Alignment.Center)
    actions.Parent = column

    self.Window = Picker.new('GeneratedClass', width + 24, column.AbsoluteSize.Y + 24)
    column.Parent = self.Window.Body
    self.Window.Modal.Open(if name then self.AcceptButton.Root else self.BackButton.Root)
end

function Interview:Destroy()
    self:ClosePage()
end

return table.freeze(Interview)
