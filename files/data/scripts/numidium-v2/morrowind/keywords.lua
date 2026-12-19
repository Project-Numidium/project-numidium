-- Dialogue discovery and clickable transcript links must agree on word boundaries.
local Keywords = {}

function Keywords.Normalize(text)
    return (text:gsub('@([^#]+)#', function(phrase)
        return (phrase:gsub('\127+$', ''))
    end))
end

function Keywords.Find(text, topics)
    local folded = string.lower(text)
    local matches = {}

    for topic in pairs(topics) do
        local term = string.lower(topic)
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

return table.freeze(Keywords)
