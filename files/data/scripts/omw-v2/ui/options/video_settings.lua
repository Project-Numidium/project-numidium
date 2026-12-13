local ui = OpenMW.UI
local theme = ui.Morrowind
local services = OpenMW.Services
local settings = services.SettingsService
local display = services.DisplayService
local render = services.RenderService
local text = services.L10NService.GetContext('OMWEngine')
local interface = services.L10NService.GetContext('Interface')
local menuText = services.L10NService.GetContext('LuaV2Title')
local enum = OpenMW.Enum
local layout = ui.LayoutVector.new
local fill = layout(1, 0, 1, 0)
local label = theme.Label.new
local flow = require('scripts.omw-v2.ui.layout')
local pixels, fraction = ui.GridTrack.Pixels, ui.GridTrack.Fraction

local function choices(values, caption)
    local result = {}
    for i, value in values do
        local name = if type(value) == 'userdata' then value.Name else tostring(value)
        result[i] = {Name = name, Value = value, Label = caption and caption(value, i) or name}
    end
    return result
end

local function resolutionName(mode)
    return string.format('%d × %d', mode.Width, mode.Height)
end

local function new(parent, confirm)
    local root = ui.Frame.new()
    root.Name = 'VideoPage'
    root.Size = fill
    root.Parent = parent
    local sections, active = {}, nil
    local dropdowns = theme.Dropdown.new(root, function(open)
        if active then active.Root.Enabled = not open end
    end)
    local shell = flow.Grid(root, {fraction(1)}, {pixels(6), pixels(24), pixels(8), fraction(1)})
    local header = flow.Row(shell, 4, ui.Insets.new(8, 0, 8, 0))
    header.GridRow = 2

    local function section(name)
        local tab = theme.Button.new({FitWidthToContent = true})
        tab.Root.Name = name .. 'Tab'
        tab.Label.Text = text(name)
        tab.Root.Size = layout(0, 0, 0, 24)
        tab.Root.Parent = header
        local view = theme.ScrollPanel.new()
        local page = view.Root
        page.GridRow = 4
        page.Visible = false
        page.Parent = shell
        local body = flow.Column(view.Content, 0, ui.Insets.new(8, 2, 8, 4))
        body.Name = name .. 'Settings'
        local item = {Root = page, Body = body, Tab = tab, Height = 6, Scroll = view, First = nil}
        table.insert(sections, item)
        tab.Activated:Connect(function()
            dropdowns.Close(false)
            for _, other in sections do
                other.Root.Visible = other == item
                other.Tab.SetSelected(other == item)
            end
            active = item
            if item.First then item.First:Focus() end
        end)
        return item
    end

    local function place(section, widget)
        section.First = section.First or widget
        section.Scroll.RevealOnFocus(widget)
        return widget
    end

    local function row(section, height)
        local container = ui.Frame.new()
        container.Size = layout(1, 0, 0, height)
        container.FlexShrink = 0
        container.Parent = section.Body
        section.Height += height
        return container
    end

    local function picker(section, group, name, caption, entries, options)
        options = options or {}
        local columns = flow.Grid(row(section, 32), {fraction(.52), fraction(.48)}, {pixels(24)})
        columns.GridColumnGap = 2
        label(columns, caption)
        local control = dropdowns.Add({
            Name = name, Parent = columns, Choices = entries, Size = layout(1, 0, 1, 0),
            Select = options.Select or function(value) group[name] = value end,
        })
        local function update(value)
            if options.Format then
                local formatted = options.Format(value)
                control.SetValue(formatted, formatted)
            else
                control.SetValue(value, options.Fallback or tostring(value))
            end
        end
        update(group[name])
        group:GetChangedSignal(name):Connect(update, control.Root)
        place(section, control.Root)
        return control
    end

    local function toggle(section, group, name, key)
        local columns = flow.Grid(row(section, 28), {pixels(60), fraction(1)}, {pixels(24)})
        columns.GridColumnGap = 8
        local item = theme.Button.new()
        item.Root.Name = name
        item.Root.GridColumn = 1
        item.Root.Parent = columns
        local caption = label(columns, text(key))
        caption.GridColumn = 2
        local function update(value)
            item.Label.Text = interface(if value then 'On' else 'Off')
        end
        update(group[name])
        group:GetChangedSignal(name):Connect(update, item.Root)
        item.Activated:Connect(function() group[name] = not group[name] end)
        place(section, item.Root)
        return item, caption
    end

    local function slider(section, group, name, key, minimum, maximum, step, format)
        local fields = flow.Grid(row(section, 44), {fraction(1)}, {pixels(20), pixels(1), pixels(18)})
        local caption = label(fields, '')
        local item = theme.Slider.new()
        item.Root.Name = name
        item.Root.GridRow = 3
        item.Root.Parent = fields
        item.Maximum, item.Minimum, item.Step = maximum, minimum, step
        local function update(value)
            item.Value = value
            caption.Text = text(key, format and format(value) or {value = value})
        end
        update(group[name])
        group:GetChangedSignal(name):Connect(update, item.Root)
        item.ValueChanged:Connect(function(value) group[name] = value end)
        place(section, item.Root)
        return item, caption
    end

    local video = section('Video')
    active = video
    video.Root.Visible = true
    video.Tab.SetSelected(true)
    local modes, byName = {}, {}
    for i, mode in display:GetDisplayModes() do
        local name = resolutionName(mode)
        modes[i] = {Name = name, Value = name, Label = name}
        byName[name] = mode
    end
    local resolution = picker(video, settings.Video, 'Resolution', menuText('Resolution'), modes, {
        Format = resolutionName,
        Select = function(value, trigger)
            confirm(text('ConfirmResolution'), trigger, function() settings.Video.Resolution = byName[value] end)
        end,
    })
    local windowMode = enum.WindowMode
    local modePicker = picker(video, settings.Video, 'WindowMode', text('WindowMode'),
        choices({windowMode.Fullscreen, windowMode.BorderlessFullscreen, windowMode.Windowed}, function(_, i)
            return text(({'WindowModeFullscreen', 'WindowModeWindowedFullscreen', 'WindowModeWindowed'})[i])
        end))
    local sync = enum.VSyncMode
    picker(video, settings.Video, 'VSyncMode', text('VSync'),
        choices({sync.Disabled, sync.Enabled, sync.Adaptive}, function(_, i)
            return if i == 3 then text('VSyncAdaptive') else interface(if i == 1 then 'Off' else 'On')
        end))
    local border = toggle(video, settings.Video, 'WindowBorder', 'WindowBorder')
    toggle(video, settings.Graphics, 'PostProcessing', 'PostProcessing')
    slider(video, settings.Camera, 'FieldOfView', 'FieldOfViewValue', 30, 110, 1)
    if display.SupportsGammaCorrection then
        slider(video, settings.Video, 'Gamma', 'GammaCorrectionValue', .1, 3, .01)
    end
    label(row(video, 38), text('FrameRateHint'), layout(1, 0, 0, 36))
    local hint = label(video.Body, text('WindowModeHint'), layout(1, 0, 0, 36))
    hint.FlexShrink = 0
    local function updateWindowMode(value)
        local borderless = value == windowMode.BorderlessFullscreen
        resolution.SetEnabled(not borderless)
        border.SetEnabled(value == windowMode.Windowed)
        hint.Visible = borderless
        video.Scroll.Content.Size = layout(1, 0, 0, video.Height + (if borderless then 38 else 0))
    end
    updateWindowMode(settings.Video.WindowMode)
    settings.Video:GetChangedSignal('WindowMode'):Connect(updateWindowMode, root)
    if not resolution.Root.Enabled then video.First = modePicker.Root end

    local detail = section('DetailLevel')
    picker(detail, settings.Graphics, 'TextureFiltering', text('TextureFiltering'),
        choices({'Bilinear', 'Trilinear'}, function(value) return text('TextureFiltering' .. value) end),
        {Fallback = text('TextureFilteringOther')})
    picker(detail, settings.Graphics, 'Anisotropy', text('Anisotropy'), choices({0, 2, 4, 8, 16}, function(value)
        return if value == 0 then interface('Off') else tostring(value) .. '×'
    end))
    if render:UsesDistantTerrain() then
        slider(detail, settings.Camera, 'ViewingDistance', 'ViewDistanceValue', 2500, 7168, 1)
    else
        slider(detail, settings.Camera, 'ViewingDistance', 'ViewDistanceValueCells', 2500, 81920, 1,
            function(value) return {cells = value / 8192} end)
    end

    local water = section('Water')
    toggle(water, settings.Water, 'Shader', 'WaterShader')
    toggle(water, settings.Water, 'Refraction', 'Refraction')
    toggle(water, settings.Water, 'SunlightScattering', 'SunlightScattering')
    toggle(water, settings.Water, 'WobblyShores', 'WobblyShores')
    picker(water, settings.Water, 'TextureSize', text('WaterShaderTextureQuality'),
        choices({512, 1024, 2048}, function(_, i) return text(({'QualityLow', 'QualityMedium', 'QualityHigh'})[i]) end),
        {Format = function(value) return if value >= 2048 then 2048 elseif value >= 1024 then 1024 else 512 end})
    picker(water, settings.Water, 'ReflectionDetail', text('ReflectionShaderDetail'),
        choices({0, 1, 2, 3, 4, 5}, function(_, i)
            return text('ReflectionShaderDetail' .. ({'Sky', 'Terrain', 'World', 'Objects', 'Actors', 'Groundcover'})[i])
        end))
    picker(water, settings.Water, 'RainRippleDetail', text('RainRippleDetail'),
        choices({0, 1, 2}, function(_, i) return text('RainRippleDetail' .. ({'Simple', 'Sparse', 'Dense'})[i]) end))

    local lights = section('Lights')
    local clustered = toggle(lights, settings.Lighting, 'ClusteredLighting', 'LightsClusteredLighting')
    clustered.SetEnabled(render:SupportsClusteredLighting())
    local perPixel = toggle(lights, settings.Lighting, 'ForcePerPixelLighting', 'ForcePerPixelLighting')
    if not clustered.Root.Enabled then lights.First = perPixel.Root end
    toggle(lights, settings.Lighting, 'ParticlePointLighting', 'ParticlePointLighting')
    toggle(lights, settings.Lighting, 'ClampLighting', 'ClampLighting')
    toggle(lights, settings.Lighting, 'MatchSunlightToSun', 'MatchSunlightToSun')
    local falloff, falloffLabel = toggle(lights, settings.Lighting, 'ClassicFalloff', 'ClassicFalloff')
    picker(lights, settings.Lighting, 'MaxLights', text('MaxLights'), choices({8, 16, 24, 32, 40, 48, 56, 64}))
    slider(lights, settings.Lighting, 'MaximumLightDistance', 'LightsMaximumDistanceValue', 0, 8192, 1)
    slider(lights, settings.Lighting, 'LightRadiusMultiplier', 'LightRadiusMultiplierValue', 1, 5, .01)
    local brightness, brightnessLabel = slider(lights, settings.Lighting, 'MinimumInteriorBrightness',
        'LightsMinimumInteriorBrightnessValue', 0, 1, .01)
    local function lightControls()
        local usesClustered = settings.Lighting.ClusteredLighting
        falloff.Root.Visible, falloffLabel.Visible = not usesClustered, not usesClustered
        local showsBrightness = usesClustered or not settings.Lighting.ClassicFalloff
        brightness.Root.Visible, brightnessLabel.Visible = showsBrightness, showsBrightness
    end
    settings.Lighting:GetChangedSignal('ClusteredLighting'):Connect(lightControls, lights.Root)
    settings.Lighting:GetChangedSignal('ClassicFalloff'):Connect(lightControls, lights.Root)
    lightControls()
    local reset = theme.Button.new()
    reset.Root.Name = 'ResetLighting'
    reset.Root.Size = layout(0, 108, 0, 24)
    reset.Root.Parent = row(lights, 24)
    reset.Label.Text = interface('Reset')
    place(lights, reset.Root)
    reset.Activated:Connect(function()
        confirm(text('LightingResetToDefaults'), reset.Root, function() settings.Lighting:ResetToDefaults() end)
    end)

    local shadows = section('Shadows')
    for _, name in {'ActorShadows', 'PlayerShadows', 'TerrainShadows', 'ObjectShadows', 'IndoorShadows'} do
        toggle(shadows, settings.Shadows, name, name)
    end
    local warned = false
    picker(shadows, settings.Shadows, 'ComputeSceneBounds', text('ShadowPlanesComputationMethod'),
        choices({'bounds', 'primitives', 'none'}, function(_, i)
            return text('ShadowPlanesComputationMethod' .. ({'Bounds', 'Primitives', 'None'})[i])
        end), {Select = function(value, trigger)
            settings.Shadows.ComputeSceneBounds = value
            if value == 'primitives' and not warned then
                warned = true
                confirm(text('ShadowPlanesComputationMethodWarning'), trigger)
            end
        end})
    local shadowResolutions = {512, 1024, 2048, 4096}
    if not table.find(shadowResolutions, settings.Shadows.ShadowMapResolution) then
        table.insert(shadowResolutions, settings.Shadows.ShadowMapResolution)
    end
    picker(shadows, settings.Shadows, 'ShadowMapResolution', text('ShadowMapResolution'), choices(shadowResolutions))
    slider(shadows, settings.Shadows, 'MaximumShadowMapDistance', 'ShadowsMaxDistanceValue', 0, 16384, 1)

    for _, item in {detail, water, lights, shadows} do
        item.Scroll.Content.Size = layout(1, 0, 0, item.Height)
    end
    return {Root = root, Focus = function() active.Tab.Root:Focus() end, ClosePicker = dropdowns.Close}
end

return table.freeze({new = new})
