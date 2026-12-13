local FontService = OpenMW.Services.FontService

local function Wrap(Label, Message, Width)
    local Font = {Font = Label.Font, TextSize = Label.TextSize}
    local Lines = {}
    local Line = ''

    for Word in Message:gmatch('%S+') do
        local Candidate = if Line == '' then Word else Line .. ' ' .. Word
        if Line ~= '' and FontService:MeasureText(Candidate, Font).X > Width then
            table.insert(Lines, Line)
            Line = Word
        else
            Line = Candidate
        end
    end

    table.insert(Lines, Line)
    Label.Text = table.concat(Lines, '\n')
    return #Lines
end

return table.freeze({Wrap = Wrap})
