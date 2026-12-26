local devices = require('projectile_devices')
local V = devices.Vector3.new
local services = devices.Services
local projectiles = services.ProjectileService
local zero = V(0, 0, 0)
local arrow = projectiles:Create(V(0, 0, 10), V(100, 0, 0), V(0, 0, -20), 1, 3)
local position = projectiles:Sample(arrow, 1)
assert(position.X == 100 and position.Z == 0 and arrow.Remaining == 3)
local contact, elapsed = projectiles:Advance(arrow, 2, nil, nil, 0)
assert(contact.Plane and math.abs(elapsed - 1) < 0.001 and arrow.Remaining == 0)

local first = projectiles:Create(zero, V(1000, 0, 0), zero, 1, 1)
local second = projectiles:Create(V(12, 0, 0), V(-1000, 0, 0), zero, 1, 1)
assert(not projectiles:ContactTime(first, second, 0.004))
assert(math.abs(projectiles:ContactTime(first, second, 0.05) - 0.005) < 0.00001)
second.Position = V(12, 3, 0)
assert(not projectiles:ContactTime(first, second, 0.05))

require('projectile_visuals').Mount()
local launch = devices.Events['Numidium.ProjectileLaunch'].Fire
local impact = devices.Events['Numidium.ProjectileImpact'].Fire
local frame = services.RunService.PreRender.Fire
local renderer = services.RenderService
local actor = { IsValid = true, Animator = { AmmunitionPosition = V(1, 2, 3) } }
launch(actor, 'Pending1', 'arrow', 0, 0, 10, '100 0 0 -20 3 0', false)
local model = renderer.Last
assert(model.Path == 'arrow.nif' and model.Position.X == 0 and model.Position.Z == 10 and model.Glow.X == 1)
services.UIService.Paused = true
frame(1)
assert(model.Position.X == 0)
services.UIService.Paused = false
frame(0.5)
assert(model.Position.X == 50 and model.Position.Z == 7.5 and model.Velocity.Z == -10)
impact(actor, 'Pending1', 'Water', 100, 0, 0, 'FireDamage:3,')
assert(renderer.Destroyed == 1 and renderer.Ripple.X == 100 and renderer.Scale == 6)
assert(services.SoundService.Last == 'Destruction area')
launch(actor, 'Pending1', 'FireDamage,FrostDamage', 0, 0, 10, '0 100 0 0 2 0', true)
model = renderer.Last
assert(model.Path == 'multiple.nif' and model.Parts.Dummy02 == 'bolt.nif')
assert(#model.Sounds == 1 and model.Light.X == 1)
services.RunService.Stopping.Fire()
assert(renderer.Destroyed == 2)

-- A camera-relative first-person attachment must not bend the visible shot.
actor.Animator.IsLocal = true
actor.Animator.FirstPerson = true
launch(actor, 'Pending1', 'arrow', 0, 0, 10, '100 0 50 -20 3 0', false)
model = renderer.Last
assert(model.Position.X == 0 and model.Position.Y == 0 and model.Position.Z == 10)
frame(0.04)
assert(math.abs(model.Position.X - 4) < 0.0001 and model.Position.Y == 0)
assert(math.abs(model.Position.Z - 11.984) < 0.0001)
services.RunService.Stopping.Fire()
