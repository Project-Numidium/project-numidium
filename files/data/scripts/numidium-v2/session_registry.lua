-- Trusted modules shared by the client and dedicated server. Dependencies are
-- private to their entry point, including when no world scripts are installed.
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
        Session = WithMovement({'oblivion/session.lua'}),
        Simulation = WithMovement({
            'Appearance', 'oblivion/appearance.lua',
            'FallDamage', 'oblivion/fall_damage.lua',
            'Queries', 'oblivion/obscript/queries.lua',
            'Combat', 'oblivion/obscript/combat.lua',
            'EquipmentSlots', 'oblivion/equipment_slots.lua',
            'InventoryScripts', 'oblivion/obscript/inventory.lua',
            'RegisterActorCommands', 'oblivion/obscript/actor_commands.lua',
            'RegisterWorldCommands', 'oblivion/obscript/world_commands.lua',
            'RegisterCommands', 'oblivion/obscript/commands.lua',
            'Matches', 'oblivion/obscript/conditions.lua',
            'Dialogue', 'oblivion/obscript/dialogue.lua',
            'PickIdle', 'oblivion/obscript/idles.lua',
            'Lifecycle', 'oblivion/obscript/lifecycle.lua',
            'Quests', 'oblivion/obscript/quests.lua',
            'Packages', 'oblivion/obscript/packages.lua',
            'Navigation', 'oblivion/obscript/navigation.lua',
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
