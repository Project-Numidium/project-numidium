local Colors = Numidium.Colors

local function FontColor(key, fallback)
    local value = Numidium.Services.L10NService:GetFallbackString('FontColor_color_' .. key)
    local red, green, blue = value:match('(%d+),%s*(%d+),%s*(%d+)')

    if red then
        return Colors:FromRGB(tonumber(red), tonumber(green), tonumber(blue))
    end

    return Colors:FromHex(fallback)
end

return FontColor
