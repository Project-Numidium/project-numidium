-- Trusted modules shared by the client and dedicated server. Dependencies are
-- private to their entry point, including when no world scripts are installed.
-- The analyzer checks each file separately. When adding a dependency used
-- as a local by the assembled script, list it in the nearest .luaurc too.
local function WithMovement(modules)
    local dependencies = {
        'Mastery', 'oblivion/skills/mastery.lua',
        'Skills', 'oblivion/skills/skills.lua',
        'HeavyArmor', 'oblivion/skills/perks/heavy_armor.lua',
        'LightArmor', 'oblivion/skills/perks/light_armor.lua',
        'MovementSpeed', 'oblivion/movement_speed.lua',
    }
    for _, module in modules do
        table.insert(dependencies, module)
    end
    return dependencies
end

return {
    TES4 = {
        ScriptRuntime = 'OBScript',
        ObjectNamespace = 'Oblivion',
        ObjectViews = {
            'EquipmentSlots', 'oblivion/equipment_slots.lua',
            'Mastery', 'oblivion/skills/mastery.lua',
            'Skills', 'oblivion/skills/skills.lua',
            'ObjectFields', 'oblivion/actors/fields.lua',
            'oblivion/actors/views.lua',
        },
        Session = WithMovement({'oblivion/session.lua'}),
        Simulation = WithMovement({
            'Appearance', 'oblivion/appearance.lua',
            'ObjectFields', 'oblivion/actors/fields.lua',
            'ActorActions', 'oblivion/actors/actions.lua',
            'EquipmentSlots', 'oblivion/equipment_slots.lua',
            'BoundEquipment', 'oblivion/actors/bound_equipment.lua',
            'ActorAnimation', 'oblivion/animation_controller.lua',
            'ActorLife', 'oblivion/actors/life.lua',
            'ActorSkills', 'oblivion/actors/skills.lua',
            'ActorAttributes', 'oblivion/actors/attributes.lua',
            'ActorFactions', 'oblivion/actors/factions.lua',
            'ActorCombat', 'oblivion/actors/combat.lua',
            'ActorMovement', 'oblivion/actors/movement.lua',
            'ActorAI', 'oblivion/actors/ai.lua',
            'Actors', 'oblivion/actors/actor.lua',
            'ActorBridge', 'oblivion/obscript/actor_bridge.lua',
            'FallDamage', 'oblivion/fall_damage.lua',
            'Queries', 'oblivion/obscript/queries.lua',
            'InventoryScripts', 'oblivion/obscript/inventory.lua',
            'RegisterActorCommands', 'oblivion/obscript/actor_commands.lua',
            'RegisterWorldCommands', 'oblivion/obscript/world_commands.lua',
            'RegisterCommands', 'oblivion/obscript/commands.lua',
            'Matches', 'oblivion/obscript/conditions.lua',
            'Dialogue', 'oblivion/obscript/dialogue.lua',
            'PickIdle', 'oblivion/obscript/idles.lua',
            'Lifecycle', 'oblivion/obscript/lifecycle.lua',
            'Quests', 'oblivion/obscript/quests.lua',
            'Session', 'oblivion/session.lua',
            'oblivion/simulation.lua',
        }),
        Inventory = {'EquipmentSlots', 'oblivion/equipment_slots.lua', 'oblivion/equipment.lua'},
        Actors = {
            'Appearance', 'oblivion/appearance.lua',
            'Animation', 'oblivion/animation_controller.lua',
            'oblivion/actors.lua',
        },
    },
}
