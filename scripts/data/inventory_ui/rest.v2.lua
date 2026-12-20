local Services = Numidium.Services
local Dialogue = require('scripts.numidium-v2.morrowind.ui.dialogue')
local dialogue = Dialogue.new()
local frame = 0
local request = Services.ReplicationService:GetEvent('TestRest')

dialogue:Mount()

Services.RunService.PreRender:Connect(function()
    frame += 1

    if frame == 8 then
        -- The legacy console command must not open the native time advancer.
        assert(not dialogue.Page and not Services.InteractionViewService:GetPage())
        request:FireServer(25)
    elseif frame == 20 then
        assert(Services.TimeService:GetTime().Hour == 9)
        request:FireServer(2)
    elseif frame == 60 then
        assert(not dialogue.Modal.Root.Visible and not dialogue.Page)
        local clock = Services.TimeService:GetTime()

        assert(clock.TimeScale == 0 and clock.Hour == 11, 'Expected exactly two hours of SERVER time')
        print('REST_PASSED')
    end
end)
