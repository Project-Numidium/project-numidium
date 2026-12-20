-- Exit even if an assertion in the world UI leaves input captured and the simulation paused.
local frames = 0

require('scripts.numidium-v2.game').Initialize()

Numidium.Services.RunService.PreRender:Connect(function()
    if not Numidium.Services.MenuService.IsGameRunning() then
        return
    end

    frames += 1

    if frames == 75 then
        Numidium.Services.MenuService.Quit()
    end
end)
