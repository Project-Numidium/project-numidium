local FontService = Numidium.Services.FontService

local Text = {}

function Text.Measure(label)
    return FontService:MeasureText(label.Text, {Font = label.Font, TextSize = label.TextSize})
end

return table.freeze(Text)
