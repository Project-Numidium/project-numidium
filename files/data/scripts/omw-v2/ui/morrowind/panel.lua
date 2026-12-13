local Box = require('scripts.omw-v2.ui.morrowind.box')

local function CreatePanel()
    return Box.new(nil, nil, nil, true)
end

return table.freeze({new = CreatePanel})
