local services = Numidium.Services
local time = services.TimeService
local request = services.ReplicationService:CreateEvent('TestRest')

-- Isolate the requested jump from ordinary time passing while the test runs.
time:SetTimeScale(0)
request.OnServerEvent:Connect(function(player, hours)
    assert(services.MultiplayerService.IsPrivate and player.Actor)

    if hours >= 1 and hours <= 24 and hours == math.floor(hours) then
        assert(time:PassTime('Rest', hours))
    end
end)
