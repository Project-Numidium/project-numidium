local testing = require('testing_util')
local util = require('numidium.util')
local world = require('numidium.world')
local core = require('numidium.core')
local types = require('numidium.types')

if not core.contentFiles.has('Morrowind.esm') then
    error('This test requires Morrowind.esm')
end

require('global_issues')
require('global_dialogues')
require('global_mwscript')
require('global_regions')
require('global_weather')

testing.registerGlobalTest('[gameplay] content defaults exist after record setup', function()
    testing.expectEqual(core.getGMST('sCompanionShare'), 'Companion Share')
    testing.expectEqual(core.stats.Attribute.record('strength').name, core.getGMST('sAttributeStrength'))
    testing.expectEqual(core.stats.Skill.record('sneak').name, core.getGMST('sSkillSneak'))
    testing.expect(core.stats.Skill.record('sneak').skillGain[1] ~= nil)
    testing.expectEqual(core.magic.effects.records['firedamage'].name, core.getGMST('sEffectFireDamage'))
    testing.expectEqual(core.weather.records['ashstorm'].scriptId, 6)
end)

testing.registerGlobalTest('[gameplay] pause tags suspend the simulation until released', function()
    local tag = 'gameplay baseline'

    core.sendGlobalEvent('Pause', tag)
    coroutine.yield()
    coroutine.yield()

    local paused = core.isWorldPaused()
    local time = core.getSimulationTime()

    coroutine.yield()
    local elapsed = core.getSimulationTime() - time

    core.sendGlobalEvent('Unpause', tag)
    coroutine.yield()
    coroutine.yield()

    testing.expect(paused)
    testing.expectEqual(elapsed, 0)
    testing.expect(not core.isWorldPaused())
end)

testing.registerGlobalTest('[gameplay] activation can be intercepted or pick up an item for use', function()
    local activation = require('numidium.interfaces').Activation
    local player = world.players[1]
    local inventory = types.Actor.inventory(player)
    local ring = world.createObject('ring_keley')
    local attempts = 0

    ring:teleport(player.cell, player.position + util.vector3(0, 20, 10))
    coroutine.yield()

    activation.addHandlerForObject(ring, function(_, actor)
        if actor == player then
            attempts = attempts + 1
        end
        return attempts > 1
    end)

    ring:activateBy(player)
    coroutine.yield()
    coroutine.yield()
    testing.expectEqual(attempts, 1)
    testing.expectEqual(ring.parentContainer, nil)

    ring:activateBy(player)
    coroutine.yield()
    coroutine.yield()
    testing.expectEqual(attempts, 2)
    testing.expectEqual(inventory:find('ring_keley'), ring)

    core.sendGlobalEvent('UseItem', { object = ring, actor = player })
    coroutine.yield()
    coroutine.yield()
    testing.expect(types.Actor.hasEquipped(player, ring), 'Standard use should equip the ring')
    ring:remove()
end)

return {
    engineHandlers = {
        onUpdate = testing.updateGlobal,
    },
    eventHandlers = testing.globalEventHandlers,
}
