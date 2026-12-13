local Box = require('scripts.omw-v2.morrowind.ui.components.box')

local Panel = {}

function Panel.new()
    return Box.new(nil, nil, nil, true)
end

return table.freeze(Panel)
