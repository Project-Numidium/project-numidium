local Services = Numidium.Services
local players = Services.PlayerService
local private = Services.MultiplayerService.IsPrivate
local deaths = 0
local elapsed = 0
local waiting = false
local equipped = false

players.CharacterDied:Connect(function(player, actor, killer)
    assert(player.Actor == actor and not killer and actor:GetAttribute('Dead'))
    deaths += 1
    print('PLAYER_DEATH_EVENT', deaths)
end)

Services.RunService.Heartbeat:Connect(function(dt)
    local player = players:GetPlayers()[1]
    local actor = player and player.Actor

    if not actor or deaths > 2 then
        return
    end

    if not equipped then
        local inventory = Services.InventoryService

        assert(inventory:Execute(actor, 'Create', 'iron dagger', 1))

        for _, item in actor.Inventory:GetItems() do
            if item.Record.RecordId == 'iron dagger' then
                assert(inventory:Execute(actor, 'Equip', item, 1, nil, 'CarriedRight'))
                equipped = true
                break
            end
        end

        assert(equipped)
    end

    elapsed += dt

    if waiting then
        if actor:GetAttribute('Dead') then
            return
        end

        assert(not private and actor.Morrowind.Stats.Health.Current > 0)

        if deaths == 1 then
            assert(actor.Parent.Id == 'cell:Imperial Prison Ship', actor.Parent.Id)
            print('SHIP_RESPAWN')
        else
            assert(deaths == 2 and actor.Parent.Id == 'cell:Esm3ExteriorCell:-2:-9', actor.Parent.Id)
            local marker = Services.SimulationService:GetMarkerPlacement('Esm3ExteriorCell:-2:-9', 'prisonmarker')
            local offset = actor.Position - marker

            assert(math.abs(offset.X) < 2 and math.abs(offset.Y) < 2)
            assert(actor.Position.Z > 140 and actor.Position.Z < 170, 'Expected to stand on the ground below the marker')
            print('JAIL_MARKER_RESPAWN')
            deaths += 1
        end

        waiting = false
        elapsed = 0
    elseif elapsed >= 2 then
        if not private then
            Services.MWScriptService:SetCharacterGlobal(actor, 'CharGenState', if deaths == 0 then 1 else -1)
        end

        -- Repeated zero writes must only emit one event.
        actor.Morrowind.Stats.Health.Current = 0
        actor.Morrowind.Stats.Health.Current = 0
        waiting = true
    end
end)
