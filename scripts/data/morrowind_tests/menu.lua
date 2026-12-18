local testing = require('testing_util')
local core = require('openmw.core')

if not core.contentFiles.has('Morrowind.esm') then
    error('This test requires Morrowind.esm')
end

testing.registerMenuTest('[gameplay] camera distance survives a save and reload', function()
    local menu = require('openmw.menu')

    menu.newGame({ bypass = true })
    coroutine.yield()
    testing.runTest('set saved camera distance')
    menu.saveGame('camera baseline')
    coroutine.yield()

    local directory = menu.getCurrentSaveDir()
    local slot = 'camera_baseline.omwsave'

    testing.expect(menu.getSaves(directory)[slot] ~= nil)
    menu.loadGame(directory, slot)
    coroutine.yield()
    testing.runTest('check restored camera distance')
    menu.deleteGame(directory, slot)
end)

return {
    engineHandlers = {
        onFrame = testing.makeUpdateMenu(),
    },
    eventHandlers = testing.menuEventHandlers,
}
