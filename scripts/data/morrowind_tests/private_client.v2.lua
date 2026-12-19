local services = Numidium.Services
local session = services.MultiplayerService

assert(services.PhysicsService, 'TEST_ERROR Missing CLIENT physics')

assert(not services.RenderTextureService and not services.InventoryViewService, 'TEST_ERROR World script can control presentation')
assert(not services.UIService, 'TEST_ERROR Application input capture exposed to world script')
assert(session.IsPrivate and services.RunService.Role == 'Client', 'TEST_ERROR Invalid private CLIENT')
assert(session.CharacterId and not services.RunService.Heartbeat, 'TEST_ERROR Invalid private assignment')

assert(not services.PlayerControlService and not services.MovementService.RegisterValidator,
    'TEST_ERROR Movement authority on CLIENT')
local player = services.PlayerService.LocalPlayer
local actor = player.Actor
local position = actor.Position
local ground = services.PhysicsService:Raycast(
    Numidium.Vector3.new(position.X, position.Y, position.Z + 16),
    Numidium.Vector3.new(position.X, position.Y, position.Z - 512)
)

assert(not ground or (table.isfrozen(ground) and ground.Fraction >= 0 and ground.Fraction <= 1),
    'TEST_ERROR Invalid CLIENT hit')
assert(not pcall(function()
    services.PhysicsService:Spherecast(position, position, -1)
end), 'TEST_ERROR CLIENT query accepted a negative radius')

assert(player.Character.Id == session.CharacterId, 'TEST_ERROR Assigned wrong character')
assert(services.InventoryService.Request and not services.InventoryService.Execute, 'TEST_ERROR CLIENT inventory permissions')
assert(actor.Inventory and actor.Equipment and actor.Inventory.IsResolved, 'TEST_ERROR Missing CLIENT inventory')
assert(actor:GetAttribute('localOnly') == nil, 'TEST_ERROR SERVER attribute leaked')
assert(actor:GetAttribute('replicated') == 'ready', 'TEST_ERROR Missing initial actor state')
assert(actor == services.WorldService:GetObjectById(actor.Id), 'TEST_ERROR Actor identity')
assert(services.WorldService:GetCell(actor.Parent.Id) == actor.Parent, 'TEST_ERROR Missing cell')
assert(not Numidium.Morrowind.GetGameSetting, 'TEST_ERROR SERVER game settings accessible')

print('PRIVATE_CLIENT', session.WorldId, session.CharacterId)

local inventory = services.InventoryService
local close = inventory:Request("Close")
inventory.Resolved:Connect(function(result)
    if result.Sequence == close then
        assert(result.Applied, 'TEST_ERROR Private inventory request failed')
        print('PRIVATE_INVENTORY_RESULT')
    end
end)

local activation = services.ActivationService
local pending = false

assert(activation.RegisterHandler == nil, 'TEST_ERROR CLIENT can register activation rules')

activation.Resolved:Connect(function(result)
    if result.TargetId == 'missing' then
        assert(pending and result.Result == 'Rejected', 'TEST_ERROR Invalid private activation result')
        pending = false
        print('PRIVATE_INVALID_TARGET_REJECTED')
    end
end)

pending = activation:Request('missing')
assert(pending, 'TEST_ERROR Unable to queue private activation')
