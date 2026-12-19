local services = Numidium.Services
assert(not services.RenderTextureService and not services.InventoryViewService, 'TEST_ERROR SERVER can control presentation')
local session = services.MultiplayerService
local run = services.RunService
local characterId
local stepped = false

assert(not services.UIService, 'TEST_ERROR Application input capture exposed to world script')
assert(session.IsPrivate and run.Role == 'Server' and Numidium.UI == nil, 'TEST_ERROR Invalid private SERVER')
assert(session.CharacterId == nil and run.PreRender == nil, 'TEST_ERROR CLIENT services available on SERVER')

assert(not services.PlayerControlService and not services.MovementService.Request, 'TEST_ERROR CLIENT controls on SERVER')
services.MovementService:RegisterValidator(function(actorId, request)
    local actor = services.WorldService:GetObjectById(actorId)
    assert(actor == services.PlayerService:GetPlayers()[1].Actor, 'TEST_ERROR Wrong movement recipient')
    assert(table.isfrozen(request), 'TEST_ERROR Mutable movement request')
    return true
end)

session.PlayerJoined:Connect(function(id)
    assert(not characterId, 'TEST_ERROR Duplicate private admission')
    local player = services.PlayerService:GetPlayers()[1]
    local actor = player.Actor

    assert(player.Character.Id == id and player.Character.Parent == player, 'TEST_ERROR Wrong player identity')
    assert(actor:IsA('NPC') and actor:IsA('Actor'), 'TEST_ERROR Wrong player actor')
    assert(services.WorldService:GetObjectById(actor.Id) == actor, 'TEST_ERROR Actor lookup')
    assert(actor.Record == services.RecordService:GetRecord(actor.Record.RecordId), 'TEST_ERROR Actor record')
    assert(services.InventoryService.Execute and not services.InventoryService.Request, 'TEST_ERROR Inventory authority')
    assert(actor.Inventory.Parent == actor and actor.Equipment.Parent == actor, 'TEST_ERROR Inventory hierarchy')
    assert(actor.Inventory.IsResolved and actor.Inventory.TotalWeight >= 0, 'TEST_ERROR Unresolved player inventory')

    for _, item in actor.Inventory:GetItems() do
        assert(item.Parent == actor.Inventory and item.Count > 0, 'TEST_ERROR Invalid stack')
        if item.EquippedSlot then
            assert(actor.Equipment:GetItem(item.EquippedSlot) == item, 'TEST_ERROR Equipment identity')
        end
    end

    local inventory = services.InventoryService
    local weight = actor.Inventory.TotalWeight
    assert(inventory:Execute(actor, "Create", "ingred_bread_01", 2), 'TEST_ERROR Native create')

    local bread
    for _, item in actor.Inventory:GetItems() do
        if item.Record.RecordId == "ingred_bread_01" and item.Count >= 2 then
            bread = item
            break
        end
    end

    assert(bread and actor.Inventory.TotalWeight > weight, 'TEST_ERROR Native stack')
    assert(inventory:Execute(actor, "Destroy", bread, 2), 'TEST_ERROR Native removal')
    assert(math.abs(actor.Inventory.TotalWeight - weight) < 0.001, 'TEST_ERROR Native weight drift')
    print('PRIVATE_INVENTORY', actor.Inventory.Id)

    assert(actor.Parent:IsA('Cell'), 'TEST_ERROR Actor parent')
    assert(type(Numidium.Morrowind.GetGameSetting('iMaxActivateDist')) == 'number', 'TEST_ERROR Game setting')

    local physics = assert(services.PhysicsService, 'TEST_ERROR Missing SERVER physics')
    local position = actor.Position
    local from = Numidium.Vector3.new(position.X, position.Y, position.Z + 64)
    local to = Numidium.Vector3.new(position.X, position.Y, position.Z - 512)
    local hit = physics:Raycast(from, to)
    assert(type(physics:OverlapsCapsule(from, 16, 120)) == 'boolean', 'TEST_ERROR Invalid overlap result')

    if hit then
        assert(hit.Fraction >= 0 and hit.Fraction <= 1, 'TEST_ERROR Invalid ray fraction')
        assert(physics:Capsulecast(from, to, 1, 4), 'TEST_ERROR Missing capsule contact')
        print('PRIVATE_PHYSICS_HIT', hit.Position.Z)
    end

    actor:SetAttribute('localOnly', true)
    actor:SetAttribute('replicated', 'ready', true)
    characterId = id
    print('PRIVATE_JOIN', session.WorldId, id)
end)

run.Heartbeat:Connect(function()
    assert(characterId, 'TEST_ERROR Private simulation stepped without a player')

    if not stepped then
        print('PRIVATE_TICK', session.WorldId)
        stepped = true
    end
end)

session.PlayerLeft:Connect(function(id)
    assert(id == characterId, 'TEST_ERROR Wrong character left private world')
    characterId = nil
    print('PRIVATE_LEAVE', session.WorldId, id)
end)

run.Stopping:Connect(function()
    assert(not characterId, 'TEST_ERROR Private world stopped before player removal')
    print('PRIVATE_STOP', session.WorldId)
end)

local activation = services.ActivationService
assert(activation.Request == nil, 'TEST_ERROR SERVER can issue CLIENT activation requests')

activation:RegisterHandler(function(request)
    assert(request.TargetId ~= 'missing', 'TEST_ERROR Unknown target reached activation handlers')
end)
