local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Alignment = Numidium.Enum.Alignment
local Colors = Numidium.Colors
local FontService = Numidium.Services.FontService
local TextButton = require('scripts.numidium-v2.ui.components.text_button')
local Layout = require('scripts.numidium-v2.ui.layout')
local Keywords = require('scripts.numidium-v2.morrowind.keywords')

local function FontColor(key, fallback)
    local value = Numidium.Services.L10NService:GetFallbackString('FontColor_color_' .. key)
    local red, green, blue = value:match('(%d+),%s*(%d+),%s*(%d+)')

    if red then
        return Colors:FromRGB(tonumber(red), tonumber(green), tonumber(blue))
    end

    return Colors:FromHex(fallback)
end

local Text = {
    Normal = FontColor('normal', '#caa560'),
    Disabled = FontColor('disabled', '#b3a887'),
    Heading = FontColor('header', '#dfc99f'),
    Notification = FontColor('notify', '#dfc99f'),
    Link = FontColor('link', '#707ecf'),
    Specific = FontColor('active', '#6070ca'),
    Exhausted = Colors:FromHex('#656565'),
    Choice = FontColor('answer', '#96321e'),
    Disposition = FontColor('magic', '#35459f'),
}

local highlight = FontColor('normal_over', '#dfc99f')
local linkHighlight = FontColor('link_over', '#8f9bda')
local pressed = FontColor('normal_pressed', '#f3eddd')
local lineHeight = FontService:MeasureText('Ag').Y

function Text.Button(parent, caption, color, activate)
    local button = TextButton.new()
    button.Label.Text = caption
    button.Label.TextAlignH = Alignment.Start
    button.Label.TextColor = color

    button.Root.Size = LayoutVector.new(1, 0, 0, lineHeight)
    button.Root.Parent = parent

    button.StateChanged:Connect(function(control)
        local active = control.Hovered or control.Focused
        local hover = if color == Text.Link or color == Text.Specific then linkHighlight else highlight

        control.Label.TextColor = if control.Pressed then pressed elseif active then hover else color
    end)
    button.Activated:Connect(activate)

    return button
end

function Text.Paragraph(parent, caption, color)
    local label = UI.Morrowind.Label.new()
    label.Size = LayoutVector.new(1, 0, 0, lineHeight)
    label.Text = caption
    label.TextAlignH = Alignment.Start
    label.TextColor = color
    label.TextWrapped = true
    label.FitHeightToContent = true
    label.Parent = parent

    return label
end

local function AddSpan(row, text, index, selectTopic)
    if text == '' then
        return
    end

    local width = FontService:MeasureText(text).X
    local size = LayoutVector.new(0, width, 0, lineHeight)

    if index then
        local link = Text.Button(row, text, Text.Link, function() selectTopic(index) end)
        link.Root.Name = 'TopicLink'
        link.Root.Size = size
    else
        local label = UI.Morrowind.Label.new()
        label.Size = size
        label.Text = text
        label.TextAlignH = Alignment.Start
        label.TextColor = Text.Normal
        label.Parent = row
    end
end

-- Wrap once using the renderer's font metrics. Intersect topic spans with each
-- line so a phrase crossing a line break remains clickable on both lines.
function Text.Response(parent, text, width, topics, selectTopic)
    local matches = Keywords.Find(text, topics)

    if #matches == 0 then
        Text.Paragraph(parent, text, Text.Normal)
        return
    end

    local wrapped = FontService:WrapText(text, width)
    local offset = 1

    for _, line in ipairs(string.split(wrapped, '\n')) do
        local row = Layout.Row(parent)
        row.Size = LayoutVector.new(1, 0, 0, lineHeight)
        row.FlexAlignItems = Alignment.Center

        local first = string.find(text, line, offset, true) or offset
        local last = first + #line - 1
        local cursor = first

        for _, match in ipairs(matches) do
            if match.Last >= first and match.First <= last then
                local startIndex = math.max(first, match.First)
                local endIndex = math.min(last, match.Last)

                AddSpan(row, text:sub(cursor, startIndex - 1), nil, selectTopic)
                AddSpan(row, text:sub(startIndex, endIndex), topics[match.Topic], selectTopic)
                cursor = endIndex + 1
            end
        end

        AddSpan(row, text:sub(cursor, last), nil, selectTopic)
        offset = last + 1
    end
end

return table.freeze(Text)
