local Services = Numidium.Services
local Dialogue = require('scripts.numidium-v2.morrowind.ui.dialogue')
local Generation = require('scripts.numidium-v2.morrowind.ui.class.generation')
local dialogue = Dialogue.new()
dialogue:Mount()

local actor = Services.PlayerService.LocalPlayer.Actor

if actor:GetAttribute('Class') == 'agent' then
    assert(actor.Morrowind.ClassId == 'agent')
    print('RESUMED_WORLD')
    print('INTERVIEW_PASSED')
    return
end

-- Rows are Combat scores from 0 to 10. Each row starts at 0 Magic and ends at 0 Stealth.
local expected = {
    'thief thief thief thief spellsword witchhunter battlemage mage mage mage mage',
    'thief thief thief assassin spellsword witchhunter battlemage mage mage mage',
    'thief thief acrobat monk spellsword witchhunter sorcerer mage mage',
    'thief agent pilgrim warrior spellsword witchhunter healer mage',
    'rogue rogue rogue rogue rogue rogue rogue',
    'archer archer scout archer archer archer',
    'knight crusader knight barbarian knight',
    'warrior warrior warrior warrior',
    'warrior warrior warrior',
    'warrior warrior',
    'warrior',
}

for combat = 0, 10 do
    local results = string.split(expected[combat + 1], ' ')

    for magic = 0, 10 - combat do
        local generation = Generation.new()
        generation.Scores = {Combat = combat, Magic = magic, Stealth = 10 - combat - magic}
        assert(generation:GetClassId() == results[magic + 1])
    end
end

local keys = {Combat = 'AnswerOne', Magic = 'AnswerTwo', Stealth = 'AnswerThree'}

local function Answer(dialog, number, specialization)
    local interview = dialog.Interview
    local generation = interview.Generation
    local question = dialog.Questions[number]

    assert(generation.Number == number and interview.Prompt.Text == question.Text)
    assert(interview.Voice == 'vo/misc/chargen qa' .. number .. '.wav')

    local choice
    local shortest = math.huge
    local tallest = 0

    for index, answer in ipairs(generation.Answers) do
        local button = interview.Buttons[index]
        local size = button.Root.AbsoluteSize
        local key = 'Question_' .. number .. '_' .. keys[answer.Specialization]

        shortest = math.min(shortest, size.Y)
        tallest = math.max(tallest, size.Y)

        assert(size.X == 500 and size.Y >= 24)
        assert(button.Label.Text == Services.L10NService:GetFallbackString(key))

        if answer.Specialization == specialization then
            choice = button
        end
    end

    -- The first question mixes a single-line answer with wrapped ones, in random order.
    if number == 1 then
        assert(shortest == 24 and tallest > shortest)
    end

    assert(choice):FireActivated({})
end

local frames = 0
local submitted = false

Services.RunService.PreRender:Connect(function()
    local page = Services.InteractionService:GetCurrent()

    if submitted then
        if not page then
            assert(actor:GetAttribute('Class') == 'agent')
            print('INTERVIEW_PASSED')
            submitted = false
        end

        return
    end

    if not page then
        return
    end

    local dialog = assert(dialogue.Prompt)

    if page.Prompt == 'Race' then
        dialog:Finish(1)
        return
    end

    assert(page.Prompt == 'Class')
    frames += 1

    if frames == 12 then
        dialog.QuestionsButton:FireActivated({})
    elseif frames == 20 then
        assert(dialog.Interview)
        dialog:Back()
        assert(Services.SoundService.IsVoiceDone() and dialog.Menu.Modal.Root.Visible)
    elseif frames == 24 then
        dialog.QuestionsButton:FireActivated({})
    elseif frames >= 60 and frames <= 96 and frames % 4 == 0 then
        Answer(dialog, (frames - 60) / 4 + 1, 'Magic')
    elseif frames == 104 then
        assert(Services.SoundService.IsVoiceDone())
        assert(dialog.Interview.Artwork.Source == 'textures/levelup/mage.dds')
        dialog.Interview.BackButton:FireActivated({})
        assert(dialog.Menu.Modal.Root.Visible and not dialog.Interview)
        assert(actor:GetAttribute('Class') ~= 'mage')
    elseif frames == 108 then
        dialog.QuestionsButton:FireActivated({})
    elseif frames >= 112 and frames <= 148 and frames % 4 == 0 then
        local number = (frames - 112) / 4 + 1
        local specialization = if number <= 3 then 'Combat' elseif number == 4 then 'Magic' else 'Stealth'

        Answer(dialog, number, specialization)
    elseif frames == 162 then
        dialog.Interview:Navigate(nil, 'dpleft')
    elseif frames == 170 then
        assert(Services.UIService:GetFocusedWidget() == dialog.Interview.BackButton.Root)
        dialog.Interview:Navigate(nil, 'Right')
    elseif frames == 188 then
        assert(Services.UIService:GetFocusedWidget() == dialog.Interview.AcceptButton.Root)
        assert(dialog.Interview.ClassName.Text == 'Agent')
        assert(dialog.Interview.Artwork.Source == 'textures/levelup/agent.dds')
        assert(Services.SoundService.IsVoiceDone())
        dialog.Interview.AcceptButton:FireActivated({})
        submitted = true
    end
end)
