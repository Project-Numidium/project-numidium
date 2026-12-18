-- Exit even if an assertion in the world UI leaves input captured and the simulation paused.
local frames = 0

OpenMW.Services.RunService.PreRender:Connect(function()
    frames += 1

    if frames == 75 then
        OpenMW.Services.MenuService.Quit()
    end
end)
