local L10NService = Numidium.Services.L10NService

local Generation = {}
Generation.__index = Generation

function Generation.new()
    local self = setmetatable({}, Generation)
    self.Number = 0
    self.Scores = {Combat = 0, Magic = 0, Stealth = 0}

    return self
end

function Generation.LoadQuestions()
    local questions = {}

    for number = 1, 10 do
        local prefix = 'Question_' .. number .. '_'
        local question = {
            Text = L10NService:GetFallbackString(prefix .. 'Question'),
            Voice = 'vo/misc/chargen qa' .. number .. '.wav',
            Answers = {
                {Text = L10NService:GetFallbackString(prefix .. 'AnswerOne'), Specialization = 'Combat'},
                {Text = L10NService:GetFallbackString(prefix .. 'AnswerTwo'), Specialization = 'Magic'},
                {Text = L10NService:GetFallbackString(prefix .. 'AnswerThree'), Specialization = 'Stealth'},
            },
        }

        if question.Text == '' then
            return nil
        end

        for _, answer in ipairs(question.Answers) do
            if answer.Text == '' then
                return nil
            end
        end

        table.insert(questions, question)
    end

    return questions
end

function Generation:NextQuestion(questions)
    self.Number += 1
    local question = questions[self.Number]

    if not question then
        return nil
    end

    -- Shuffle whole answers so the score always follows its caption.
    self.Answers = table.clone(question.Answers)

    for index = #self.Answers, 2, -1 do
        local other = math.random(index)
        self.Answers[index], self.Answers[other] = self.Answers[other], self.Answers[index]
    end

    return question
end

function Generation:Choose(index)
    local specialization = self.Answers[index].Specialization
    self.Scores[specialization] += 1
end

function Generation:GetClassId()
    local combat = self.Scores.Combat
    local magic = self.Scores.Magic
    local stealth = self.Scores.Stealth

    -- The original interview checks Combat before Magic, even when Magic scores higher.
    if combat >= 7 then
        return 'warrior'
    elseif combat == 6 then
        if stealth == 1 then
            return 'barbarian'
        elseif stealth == 3 then
            return 'crusader'
        end

        return 'knight'
    elseif combat == 5 then
        if stealth == 3 then
            return 'scout'
        end

        return 'archer'
    elseif combat == 4 then
        return 'rogue'
    end

    if magic >= 7 then
        return 'mage'
    elseif magic == 6 then
        if combat == 2 then
            return 'sorcerer'
        elseif combat == 3 then
            return 'healer'
        end

        return 'battlemage'
    elseif magic == 5 then
        return 'witchhunter'
    elseif magic == 4 then
        return 'spellsword'
    end

    if stealth >= 7 then
        return 'thief'
    elseif stealth == 6 then
        if magic == 1 then
            return 'agent'
        elseif magic == 3 then
            return 'assassin'
        end

        return 'acrobat'
    elseif stealth == 5 then
        if magic == 3 then
            return 'monk'
        end

        return 'pilgrim'
    end

    return 'warrior'
end

return table.freeze(Generation)
