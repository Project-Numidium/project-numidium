---
-- Provides interfaces to interact with menu elements.
-- @context menu
-- @module menu
-- @usage local menu = require('numidium.menu')

---
-- @type STATE
-- @field [parent=#STATE] NoGame
-- @field [parent=#STATE] Running
-- @field [parent=#STATE] Ended

---
-- All possible game states returned by @{#menu.getState}
-- @field [parent=#menu] #STATE STATE

---
-- Current game state
-- @function [parent=#menu] getState
-- @return #STATE

---
-- A table of parameters for @{#menu.newGame}
-- @type NewGameOptions
-- @field #boolean bypass Skip new game video and character generation (default: false)

---
-- Start a new game
-- @function [parent=#menu] newGame
-- @param #NewGameOptions options An optional table with additional optional arguments

---
-- Exit the game
-- @function [parent=#menu] quit

return nil
