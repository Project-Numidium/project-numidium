local util = require('numidium.util')
local ui = require('numidium.ui')

local constants = require('scripts.numidium.mwui.constants')

return function(templates)
    templates.textEditLine = {
        type = ui.TYPE.TextEdit,
        props = {
            size = util.vector2(150, 0),
            autoSize = true,
            textSize = constants.textNormalSize,
            textColor = constants.normalColor,
            multiline = false,
        },
    }

    templates.textEditBox = {
        type = ui.TYPE.TextEdit,
        props = {
            size = util.vector2(150, 5 * constants.textNormalSize),
            textSize = constants.textNormalSize,
            textColor = constants.normalColor,
            multiline = true,
            wordWrap = true,
        },
    }
end