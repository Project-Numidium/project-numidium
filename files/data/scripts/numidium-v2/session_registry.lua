-- Trusted modules shared by the client and dedicated server. Dependencies are
-- private to their entry point, including when no world scripts are installed.
return {
    TES4 = {
        ScriptRuntime = 'OBScript',
        Session = {'MovementSpeed', 'oblivion/movement_speed.lua', 'oblivion/session.lua'},
        Simulation = {
            'MovementSpeed', 'oblivion/movement_speed.lua',
            'Appearance', 'oblivion/appearance.lua',
            'FallDamage', 'oblivion/fall_damage.lua',
            'RegisterCommands', 'oblivion/obscript/commands.lua',
            'Matches', 'oblivion/obscript/conditions.lua',
            'Dialogue', 'oblivion/obscript/dialogue.lua',
            'Quests', 'oblivion/obscript/quests.lua',
            'Packages', 'oblivion/obscript/packages.lua',
            'oblivion/opening.lua',
        },
        Inventory = {'oblivion/equipment.lua'},
        Actors = {
            'Appearance', 'oblivion/appearance.lua',
            'Animation', 'oblivion/animation_controller.lua',
            'oblivion/actors.lua',
        },
    },
}
