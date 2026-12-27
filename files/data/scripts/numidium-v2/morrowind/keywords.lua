-- Dialogue discovery and clickable transcript links must agree on word boundaries.
local Keywords = {}

function Keywords.Normalize(text)
    return (text:gsub('@([^#]+)#', function(phrase)
        return (phrase:gsub('\127+$', ''))
    end))
end

-- Preserve byte offsets used by the text renderer, including translated Cyrillic topics.
function Keywords.Fold(text)
    return (string.lower(text):gsub('[\195\208\209][\128-\191]', function(letter)
        local code = utf8.codepoint(letter)
        if (code >= 0x410 and code <= 0x42F) or (code >= 0xC0 and code <= 0xDE and code ~= 0xD7) then
            return utf8.char(code + 32)
        elseif code == 0x401 then
            return utf8.char(0x451)
        end
        return letter
    end))
end

function Keywords.Find(text, topics)
    local folded = Keywords.Fold(text)
    local matches = {}

    for topic in pairs(topics) do
        local term = Keywords.Fold(topic)
        local offset = 1

        while term ~= '' do
            local first, last = string.find(folded, term, offset, true)

            if not first then
                break
            end

            if first == 1 or string.find(" \t\r\n'\"([", text:sub(first - 1, first - 1), 1, true) then
                table.insert(matches, {First = first, Last = last, Topic = topic})
            end

            offset = last + 1
        end
    end

    table.sort(matches, function(left, right)
        if left.First == right.First then
            return left.Last > right.Last
        end

        return left.First < right.First
    end)

    local result = {}

    for _, match in ipairs(matches) do
        local previous = result[#result]

        if not previous or previous.Last < match.First then
            table.insert(result, match)
        elseif match.Last - match.First > previous.Last - previous.First then
            result[#result] = match
        end
    end

    return result
end

-- Intersect matches with wrapped lines. Keep each half of a split link clickable.
function Keywords.Lines(text, wrapped, matches, topics)
    local lines = {}
    local offset = 1
    for _, line in string.split(wrapped, '\n') do
        local first = string.find(text, line, offset, true) or offset
        local last = first + #line - 1
        local cursor = first
        local spans = {}

        local function Add(stop, target)
            if cursor <= stop then
                table.insert(spans, {Text = text:sub(cursor, stop), Target = target})
                cursor = stop + 1
            end
        end

        for _, match in matches do
            if match.Last >= first and match.First <= last then
                Add(math.max(first, match.First) - 1)
                Add(math.min(last, match.Last), topics[match.Topic])
            end
        end
        Add(last)
        table.insert(lines, spans)
        offset = last + 1
    end
    return lines
end

return table.freeze(Keywords)
