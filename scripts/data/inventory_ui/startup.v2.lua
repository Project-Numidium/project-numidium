-- Exit even if an assertion in the world UI leaves input captured and the simulation paused.
local frames = 0

Numidium.Services.RunService.PreRender:Connect(function()
    frames += 1

    if frames == 75 then
        Numidium.Services.MenuService.Quit()
    end
end)
