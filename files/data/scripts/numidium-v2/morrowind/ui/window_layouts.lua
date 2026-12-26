-- Fractions of the viewport. Legacy names refer to the original [Windows] preferences.
local maximized = {X = 0.015, Y = 0.02, Width = 0.97, Height = 0.875}
local inventory = {X = 0.015, Y = 0.54, Width = 0.45, Height = 0.38}

local layouts = {
    ['Morrowind.Inventory'] = {
        Legacy = 'inventory',
        Regular = inventory,
        Maximized = maximized,
    },
    ['Morrowind.InventoryContainer'] = {
        Legacy = 'inventory container',
        Regular = inventory,
        Maximized = maximized,
    },
    ['Morrowind.InventoryBarter'] = {
        Legacy = 'inventory barter',
        Regular = {X = 0.02, Y = 0.035, Width = 0.44, Height = 0.93},
        Maximized = maximized,
    },
    ['Morrowind.Alchemy'] = {
        Legacy = 'alchemy',
        Regular = {X = 0.25, Y = 0.25, Width = 0.5, Height = 0.5},
        Maximized = maximized,
    },
    ['Morrowind.Barter'] = {
        Legacy = 'barter',
        Regular = {X = 0.52, Y = 0.035, Width = 0.46, Height = 0.93},
        Maximized = maximized,
    },
    ['Morrowind.Container'] = {
        Legacy = 'container',
        Regular = {X = 0.49, Y = 0.54, Width = 0.39, Height = 0.38},
        Maximized = maximized,
    },
    ['Morrowind.Stats'] = {
        Legacy = 'stats',
        Regular = {X = 0.015, Y = 0.015, Width = 0.4275, Height = 0.45},
        Maximized = {X = 0.255, Y = 0.275, Width = 0.4275, Height = 0.45},
    },
    ['Morrowind.Magic'] = {
        Legacy = 'spells',
        Regular = {X = 0.63, Y = 0.39, Width = 0.36, Height = 0.51},
        Maximized = {X = 0.32, Y = 0.02, Width = 0.36, Height = 0.88},
    },
    ['Morrowind.Map'] = {
        Legacy = 'map',
        Regular = {X = 0.63, Y = 0.015, Width = 0.36, Height = 0.37},
        Maximized = maximized,
    },
    ['Morrowind.Console'] = {
        Legacy = 'console',
        Regular = {X = 0.01, Y = 0.01, Width = 0.98, Height = 0.43},
        Maximized = maximized,
    },
    ['Morrowind.Dialogue'] = {
        Legacy = 'dialogue',
        Regular = {X = 0.15, Y = 0.5, Width = 0.7, Height = 0.45},
        Maximized = maximized,
    },
}

local WindowLayouts = {}

function WindowLayouts.ImportPreferences()
    local UIService = Numidium.Services.UIService

    for name, layout in layouts do
        UIService:ImportWindowLayout(name, layout.Legacy)
    end
end

function WindowLayouts.GetDefaults(name, isMaximized)
    local layout = layouts[name]

    if isMaximized then
        return if layout then layout.Maximized else maximized
    end

    return if layout then layout.Regular else nil
end

return table.freeze(WindowLayouts)
