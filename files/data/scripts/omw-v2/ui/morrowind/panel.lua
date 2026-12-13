local Box = require('scripts.omw-v2.ui.morrowind.box')

local Panel = {}

function Panel.new()
    return Box.new(nil, nil, nil, true)
end

return table.freeze(Panel)
