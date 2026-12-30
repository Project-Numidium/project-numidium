-- Local emitter positions in the original hanging lantern meshes. Keep a
-- little light on the wall and bracket above the pool cast by the shade.
local Vector3 = Numidium.Vector3
local down = Vector3.new(0, 0, -1)

local function Lantern(model, x, z)
    return table.freeze({
        Model = model,
        Type = 'Spot',
        Direction = down,
        Offset = Vector3.new(x, 0, z),
        InnerAngle = 25,
        OuterAngle = 55,
        AmbientSpill = 0.075,
        Intensity = 2.7,
        CastShadows = true,
    })
end

return table.freeze({
    Lantern('l/light_de_streetlight_01.nif', 0, -19.57),
    Lantern('l/light_de_lantern_03.nif', 3.61, -19.43),
    Lantern('l/light_de_lantern_08.nif', 3.66, -17.87),
    Lantern('l/light_de_lantern_09.nif', 3.62, -20.25),
    Lantern('l/light_de_lantern_12.nif', 3.61, -17.96),
    Lantern('l/light_de_lantern_13.nif', 3.62, -19.35),
})
