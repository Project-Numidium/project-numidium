local ui = require('numidium.ui')
local util = require('numidium.util')

local constants = require('scripts.numidium.mwui.constants')

return function(templates)
    templates.disabled = {
        type = ui.TYPE.Container,
        props = {
            alpha = 0.6,
        },
        content = ui.content {
            {
                props = {
                    relativeSize = util.vector2(1, 1),
                },
                external = {
                    slot = true,
                },
            },
            {
                type = ui.TYPE.Image,
                props = {
                    resource = constants.whiteTexture,
                    color = util.color.rgb(0, 0, 0),
                    relativeSize = util.vector2(1, 1),
                },
            },
        },
    }
end