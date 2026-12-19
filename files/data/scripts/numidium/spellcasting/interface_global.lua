local util = require('numidium.util')
local I = require('numidium.interfaces')

return {
    interfaceName = 'SpellCasting',
    interface = {
        version = 1,
        explodeSpell = function(spellcast, options) end,
        inflict = function(spellcast, target, range) end,
    },
}
