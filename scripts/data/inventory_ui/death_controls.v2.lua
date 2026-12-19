local Game = require('scripts.numidium-v2.game')
local Controls = require('scripts.numidium-v2.morrowind.player_controls')
local normalStanceRequest = Controls.GetStanceRequest
local frames = 0

-- Inject a single Ready Weapon action once the local actor has entered the world.
function Controls.GetStanceRequest(state)
    if state.Enabled and not state.Dead then
        frames += 1

        if frames == 15 then
            return 'Weapon'
        end
    end

    return normalStanceRequest(state)
end

Game.StartControls()
