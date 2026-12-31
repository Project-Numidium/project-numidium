-- Trusted modules shared by the client and dedicated server. Dependencies are
-- private to their entry point, including when no world scripts are installed.
return {
    TES4 = {
        Session = {'oblivion/session.lua'},
        Simulation = {
            'Appearance', 'oblivion/appearance.lua',
            'FallDamage', 'oblivion/fall_damage.lua',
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
