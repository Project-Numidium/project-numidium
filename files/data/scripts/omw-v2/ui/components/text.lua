local FontService = OpenMW.Services.FontService

local Text = {}

function Text.Wrap(label, message, width)
    local font = {Font = label.Font, TextSize = label.TextSize}
    local lines = {}
    local line = ''

    for word in message:gmatch('%S+') do
        local candidate = if line == '' then word else line .. ' ' .. word

        if line ~= '' and FontService:MeasureText(candidate, font).X > width then
            table.insert(lines, line)
            line = word
        else
            line = candidate
        end
    end

    table.insert(lines, line)
    label.Text = table.concat(lines, '\n')

    return #lines
end

return table.freeze(Text)
