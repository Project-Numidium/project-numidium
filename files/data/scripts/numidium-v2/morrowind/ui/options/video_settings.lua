local Signal = require('scripts.numidium-v2.signal')

local UI = Numidium.UI
local MorrowindUI = UI.Morrowind
local Services = Numidium.Services
local SettingsService = Services.SettingsService
local DisplayService = Services.DisplayService
local RenderService = Services.RenderService
local LocalizeEngine = Services.L10NService.GetContext('NumidiumEngine')
local LocalizeInterface = Services.L10NService.GetContext('Interface')
local LocalizeMenu = Services.L10NService.GetContext('LuaV2Title')
local Enum = Numidium.Enum
local LayoutVector = UI.LayoutVector
local fill = LayoutVector.new(1, 0, 1, 0)
local Layout = require('scripts.numidium-v2.ui.layout')
local GridTrack = UI.GridTrack

local function CreateChoices(values, caption)
    local result = {}

    for index, value in values do
        local name = if type(value) == 'userdata' then value.Name else tostring(value)

        result[index] = {Name = name, Value = value, Label = caption and caption(value, index) or name}
    end

    return result
end

local function FormatResolution(mode)
    return string.format('%d × %d', mode.Width, mode.Height)
end

local function RegisterFocus(section, widget)
    section.First = section.First or widget
    section.Scroll.RevealOnFocus(widget)
    return widget
end

local function CreateRow(section, height)
    local container = UI.Frame.new()
    container.Size = LayoutVector.new(1, 0, 0, height)
    container.FlexShrink = 0
    container.Parent = section.Body

    section.Height += height

    return container
end

local VideoSettings = {}
VideoSettings.__index = VideoSettings

function VideoSettings.new()
    local self = setmetatable({}, VideoSettings)
    self.ConfirmationRequested = Signal.new()

    self.Root = UI.Frame.new()
    self.Root.Name = 'VideoPage'
    self.Root.Size = fill

    self.Sections, self.Active = {}, nil

    self.Dropdowns = MorrowindUI.Dropdown.new(self.Root, function(open)
        if self.Active then
            self.Active.Root.Enabled = not open
        end
    end)

    self.Shell = Layout.Grid(self.Root,
        {GridTrack.Fraction(1)},
        {GridTrack.Pixels(6), GridTrack.Pixels(24), GridTrack.Pixels(8), GridTrack.Fraction(1)})

    self.Header = Layout.Row(self.Shell, 4, UI.Insets.new(8, 0, 8, 0))
    self.Header.GridRow = 2

    self:CreateVideoPage()
    self:CreateDetailPage()
    self:CreateWaterPage()
    self:CreateLightsPage()
    self:CreateShadowsPage()

    return {
        Root = self.Root,
        ConfirmationRequested = self.ConfirmationRequested.Event,
        Focus = function() self.Active.Tab.Root:Focus() end,
        ClosePicker = self.Dropdowns.Close,
    }
end

function VideoSettings:CreateSection(name)
    local tab = MorrowindUI.Button.new({FitWidthToContent = true})
    tab.Root.Name = name .. 'Tab'
    tab.Label.Text = LocalizeEngine(name)
    tab.Root.Size = LayoutVector.new(0, 0, 0, 24)
    tab.Root.Parent = self.Header

    local view = MorrowindUI.ScrollPanel.new()
    local page = view.Root

    page.GridRow = 4
    page.Visible = false
    page.Parent = self.Shell

    local body = Layout.Column(view.Content, 0, UI.Insets.new(8, 2, 8, 4))
    body.Name = name .. 'Settings'

    local item = {Root = page, Body = body, Tab = tab, Height = 6, Scroll = view, First = nil}

    table.insert(self.Sections, item)

    tab.Activated:Connect(function() self:SelectSection(item) end)

    return item
end

function VideoSettings:SelectSection(item)
    self.Dropdowns.Close(false)

    for _, other in self.Sections do
        other.Root.Visible = other == item
        other.Tab.SetSelected(other == item)
    end

    self.Active = item

    if item.First then
        item.First:Focus()
    end
end

function VideoSettings:CreatePicker(section, group, name, caption, entries, options)
    options = options or {}

    local columns = Layout.Grid(CreateRow(section, 32),
        {GridTrack.Fraction(.52), GridTrack.Fraction(.48)},
        {GridTrack.Pixels(24)})
    columns.GridColumnGap = 2

    MorrowindUI.Label.new(columns, caption)

    local control = self.Dropdowns.Add({
        Name = name, Parent = columns, Choices = entries, Size = LayoutVector.new(1, 0, 1, 0),
        Select = options.Select or function(value) group[name] = value end,
    })

    self:UpdatePicker(control, group[name], options)

    group:GetChangedSignal(name):Connect(function(value)
        self:UpdatePicker(control, value, options)
    end, control.Root)

    RegisterFocus(section, control.Root)

    return control, columns
end

function VideoSettings:UpdatePicker(control, value, options)
    if options.Format then
        local formatted = options.Format(value)
        control.SetValue(formatted, formatted)
    else
        control.SetValue(value, options.Fallback or tostring(value))
    end
end

function VideoSettings:CreateToggle(section, group, name, key, onToggle)
    local columns = Layout.Grid(CreateRow(section, 28),
        {GridTrack.Pixels(60), GridTrack.Fraction(1)},
        {GridTrack.Pixels(24)})
    columns.GridColumnGap = 8

    local item = MorrowindUI.Button.new()
    item.Root.Name = name
    item.Root.GridColumn = 1
    item.Root.Parent = columns

    local caption = MorrowindUI.Label.new(columns, LocalizeEngine(key))
    caption.GridColumn = 2

    local function UpdateToggleLabel(value)
        item.Label.Text = LocalizeInterface(if value then 'On' else 'Off')
    end

    UpdateToggleLabel(group[name])
    group:GetChangedSignal(name):Connect(UpdateToggleLabel, item.Root)
    item.Activated:Connect(function()
        local value = not group[name]
        group[name] = value

        if onToggle then
            onToggle(value)
        end
    end)
    RegisterFocus(section, item.Root)

    return item, caption
end

function VideoSettings:CreateSlider(section, group, name, key, range, format)
    local fields = Layout.Grid(CreateRow(section, 44),
        {GridTrack.Fraction(1)},
        {GridTrack.Pixels(20), GridTrack.Pixels(1), GridTrack.Pixels(18)})

    local caption = MorrowindUI.Label.new(fields, '')

    local item = MorrowindUI.Slider.new()
    item.Root.Name = name
    item.Root.GridRow = 3
    item.Root.Parent = fields
    item.Maximum = range.Maximum
    item.Minimum = range.Minimum
    item.Step = range.Step

    local function UpdateSlider(value)
        item.Value = value
        caption.Text = LocalizeEngine(key, format and format(value) or {value = value})
    end

    UpdateSlider(group[name])
    group:GetChangedSignal(name):Connect(UpdateSlider, item.Root)
    item.ValueChanged:Connect(function(value) group[name] = value end)
    RegisterFocus(section, item.Root)

    return item, caption
end

function VideoSettings:CreateVideoPage()
    local video = self:CreateSection('Video')
    self.Active = video
    video.Root.Visible = true

    video.Tab.SetSelected(true)

    local modes, byName = {}, {}

    for index, mode in DisplayService:GetDisplayModes() do
        local name = FormatResolution(mode)
        modes[index] = {Name = name, Value = name, Label = name}
        byName[name] = mode
    end

    video.Resolution = self:CreatePicker(video, SettingsService.Video, 'Resolution', LocalizeMenu('Resolution'), modes, {
        Format = FormatResolution,
        Select = function(value, trigger)
            self.ConfirmationRequested:Fire(LocalizeEngine('ConfirmResolution'), trigger, function()
                SettingsService.Video.Resolution = byName[value]
            end)
        end,
    })

    local WindowMode = Enum.WindowMode

    local modePicker = self:CreatePicker(video, SettingsService.Video, 'WindowMode', LocalizeEngine('WindowMode'),
        CreateChoices({WindowMode.Fullscreen, WindowMode.BorderlessFullscreen, WindowMode.Windowed}, function(_, index)
            return LocalizeEngine(({'WindowModeFullscreen', 'WindowModeWindowedFullscreen', 'WindowModeWindowed'})[index])
        end))

    local Sync = Enum.VSyncMode

    self:CreatePicker(video, SettingsService.Video, 'VSyncMode', LocalizeEngine('VSync'),
        CreateChoices({Sync.Disabled, Sync.Enabled, Sync.Adaptive}, function(_, index)
            if index == 3 then
                return LocalizeEngine('VSyncAdaptive')
            elseif index == 1 then
                return LocalizeInterface('Off')
            else
                return LocalizeInterface('On')
            end
        end))

    video.WindowBorder = self:CreateToggle(video, SettingsService.Video, 'WindowBorder', 'WindowBorder')
    self:CreateToggle(video, SettingsService.Graphics, 'PostProcessing', 'PostProcessing')

    self:CreateSlider(video, SettingsService.Camera, 'FieldOfView', 'FieldOfViewValue',
        {Minimum = 30, Maximum = 110, Step = 1})

    if DisplayService.SupportsGammaCorrection then
        self:CreateSlider(video, SettingsService.Video, 'Gamma', 'GammaCorrectionValue',
            {Minimum = .1, Maximum = 3, Step = .01})
    end

    MorrowindUI.Label.new(CreateRow(video, 38), LocalizeEngine('FrameRateHint'), LayoutVector.new(1, 0, 0, 36))

    video.Hint = MorrowindUI.Label.new(video.Body, LocalizeEngine('WindowModeHint'), LayoutVector.new(1, 0, 0, 36))
    video.Hint.FlexShrink = 0

    self:UpdateWindowMode(video, SettingsService.Video.WindowMode)

    SettingsService.Video:GetChangedSignal('WindowMode'):Connect(function(value)
        self:UpdateWindowMode(video, value)
    end, self.Root)

    if not video.Resolution.Root.Enabled then
        video.First = modePicker.Root
    end
end

function VideoSettings:UpdateWindowMode(video, value)
    local borderless = value == Enum.WindowMode.BorderlessFullscreen
    video.Resolution.SetEnabled(not borderless)
    video.WindowBorder.SetEnabled(value == Enum.WindowMode.Windowed)

    video.Hint.Visible = borderless

    local hintHeight = if borderless then 38 else 0

    video.Scroll.Content.Size = LayoutVector.new(1, 0, 0, video.Height + hintHeight)
end

function VideoSettings:CreateDetailPage()
    local detail = self:CreateSection('DetailLevel')
    self:CreatePicker(detail, SettingsService.Graphics, 'TextureFiltering', LocalizeEngine('TextureFiltering'),
        CreateChoices({'Bilinear', 'Trilinear'}, function(value) return LocalizeEngine('TextureFiltering' .. value) end),
        {Fallback = LocalizeEngine('TextureFilteringOther')})

    self:CreatePicker(detail, SettingsService.Graphics, 'Anisotropy', LocalizeEngine('Anisotropy'), CreateChoices({0, 2, 4, 8, 16}, function(value)
        return if value == 0 then
            LocalizeInterface('Off')
        else
            tostring(value) .. '×'
    end))

    local cellSize = 8192
    local terrain = SettingsService.Terrain
    local camera = SettingsService.Camera
    local distance = self:CreateSlider(detail, camera, 'ViewingDistance', 'ViewDistanceValueCells',
        {Minimum = cellSize / 4, Maximum = math.max(10 * cellSize, camera.ViewingDistance), Step = 1},
        function(value) return {cells = value / cellSize} end)

    MorrowindUI.Label.new(CreateRow(detail, 26), LocalizeEngine('TerrainApplyHint'), LayoutVector.new(1, 0, 0, 22))
    self:CreateToggle(detail, terrain, 'DistantTerrain', 'DistantLand', function(enabled)
        -- Profiles saved by the launcher can have both switches off.
        if enabled then
            terrain.ObjectPaging = true
        end
    end)

    local paging = self:CreateToggle(detail, terrain, 'ObjectPaging', 'ObjectPaging')
    local activeGrid = self:CreateToggle(detail, terrain, 'ObjectPagingActiveGrid', 'ObjectPagingActiveGrid')
    local minSize = self:CreateSlider(detail, terrain, 'ObjectPagingMinSize', 'ObjectPagingMinSizeValue',
        {Minimum = .001, Maximum = .25, Step = .001})

    local function UpdateTerrainControls()
        local enabled = terrain.DistantTerrain
        local pageObjects = enabled and terrain.ObjectPaging

        -- Preserve long distances from existing profiles, even when distant land is off.
        distance.Maximum = math.max(camera.ViewingDistance, if enabled then 10 * cellSize else 7168)
        distance.Value = camera.ViewingDistance
        paging.SetEnabled(enabled)
        activeGrid.SetEnabled(pageObjects)
        minSize.Root.Enabled = pageObjects
    end

    terrain:GetChangedSignal('DistantTerrain'):Connect(UpdateTerrainControls, detail.Root)
    terrain:GetChangedSignal('ObjectPaging'):Connect(UpdateTerrainControls, detail.Root)
    UpdateTerrainControls()

    detail.Scroll.Content.Size = LayoutVector.new(1, 0, 0, detail.Height)
end

function VideoSettings:CreateWaterPage()
    local water = self:CreateSection('Water')
    self:CreateToggle(water, SettingsService.Water, 'Shader', 'WaterShader')
    self:CreateToggle(water, SettingsService.Water, 'Refraction', 'Refraction')
    self:CreateToggle(water, SettingsService.Water, 'SunlightScattering', 'SunlightScattering')
    self:CreateToggle(water, SettingsService.Water, 'WobblyShores', 'WobblyShores')

    self:CreatePicker(water, SettingsService.Water, 'TextureSize', LocalizeEngine('WaterShaderTextureQuality'),
        CreateChoices({512, 1024, 2048}, function(_, index) return LocalizeEngine(({'QualityLow', 'QualityMedium', 'QualityHigh'})[index]) end),
        {Format = function(value)
            return if value >= 2048 then
                2048
            elseif value >= 1024 then
                1024
            else
                512
        end})

    self:CreatePicker(water, SettingsService.Water, 'ReflectionDetail', LocalizeEngine('ReflectionShaderDetail'),
        CreateChoices({0, 1, 2, 3, 4, 5}, function(_, index)
            return LocalizeEngine('ReflectionShaderDetail' .. ({'Sky', 'Terrain', 'World', 'Objects', 'Actors', 'Groundcover'})[index])
        end))

    self:CreatePicker(water, SettingsService.Water, 'RainRippleDetail', LocalizeEngine('RainRippleDetail'),
        CreateChoices({0, 1, 2}, function(_, index) return LocalizeEngine('RainRippleDetail' .. ({'Simple', 'Sparse', 'Dense'})[index]) end))

    water.Scroll.Content.Size = LayoutVector.new(1, 0, 0, water.Height)
end

function VideoSettings:CreateLightsPage()
    local lights = self:CreateSection('Lights')
    local clustered = self:CreateToggle(lights, SettingsService.Lighting, 'ClusteredLighting', 'LightsClusteredLighting')

    clustered.SetEnabled(RenderService:SupportsClusteredLighting())

    local perPixel = self:CreateToggle(lights, SettingsService.Lighting, 'ForcePerPixelLighting', 'ForcePerPixelLighting')

    if not clustered.Root.Enabled then
        lights.First = perPixel.Root
    end

    self:CreateToggle(lights, SettingsService.Lighting, 'ParticlePointLighting', 'ParticlePointLighting')
    self:CreateToggle(lights, SettingsService.Lighting, 'ClampLighting', 'ClampLighting')
    self:CreateToggle(lights, SettingsService.Lighting, 'MatchSunlightToSun', 'MatchSunlightToSun')

    lights.Falloff, lights.FalloffLabel = self:CreateToggle(lights, SettingsService.Lighting, 'ClassicFalloff', 'ClassicFalloff')
    lights.MaxLights, lights.MaxLightsRow = self:CreatePicker(lights, SettingsService.Lighting, 'MaxLights',
        LocalizeEngine('MaxLights'), CreateChoices({8, 16, 24, 32, 40, 48, 56, 64}))

    self:CreateSlider(lights, SettingsService.Lighting, 'MaximumLightDistance', 'LightsMaximumDistanceValue',
        {Minimum = 0, Maximum = 8192, Step = 1})

    self:CreateSlider(lights, SettingsService.Lighting, 'LightRadiusMultiplier', 'LightRadiusMultiplierValue',
        {Minimum = 1, Maximum = 5, Step = .01})

    lights.Brightness, lights.BrightnessLabel = self:CreateSlider(lights, SettingsService.Lighting, 'MinimumInteriorBrightness',
        'LightsMinimumInteriorBrightnessValue',
        {Minimum = 0, Maximum = 1, Step = .01})

    for _, setting in {'ClusteredLighting', 'ClassicFalloff'} do
        SettingsService.Lighting:GetChangedSignal(setting):Connect(function()
            self:UpdateLightControls(lights)
        end, lights.Root)
    end

    self:UpdateLightControls(lights)

    local reset = MorrowindUI.Button.new()
    reset.Root.Name = 'ResetLighting'
    reset.Root.Size = LayoutVector.new(0, 108, 0, 24)
    reset.Root.Parent = CreateRow(lights, 24)
    reset.Label.Text = LocalizeInterface('Reset')

    RegisterFocus(lights, reset.Root)

    reset.Activated:Connect(function()
        self.ConfirmationRequested:Fire(LocalizeEngine('LightingResetToDefaults'), reset.Root, function()
            SettingsService.Lighting:ResetToDefaults()
        end)
    end)

    lights.Scroll.Content.Size = LayoutVector.new(1, 0, 0, lights.Height)
end

function VideoSettings:UpdateLightControls(lights)
    local clustered = SettingsService.Lighting.ClusteredLighting

    lights.Falloff.Root.Visible = not clustered
    lights.FalloffLabel.Visible = not clustered
    lights.MaxLightsRow.Visible = not clustered

    local showBrightness = clustered or not SettingsService.Lighting.ClassicFalloff

    lights.Brightness.Root.Visible = showBrightness
    lights.BrightnessLabel.Visible = showBrightness
end

function VideoSettings:CreateShadowsPage()
    local shadows = self:CreateSection('Shadows')

    for _, name in {'ActorShadows', 'PlayerShadows', 'TerrainShadows', 'ObjectShadows', 'IndoorShadows'} do
        self:CreateToggle(shadows, SettingsService.Shadows, name, name)
    end

    local warned = false
    self:CreatePicker(shadows, SettingsService.Shadows, 'ComputeSceneBounds', LocalizeEngine('ShadowPlanesComputationMethod'),
        CreateChoices({'bounds', 'primitives', 'none'}, function(_, index)
            return LocalizeEngine('ShadowPlanesComputationMethod' .. ({'Bounds', 'Primitives', 'None'})[index])
        end), {Select = function(value, trigger)
            SettingsService.Shadows.ComputeSceneBounds = value

            if value == 'primitives' and not warned then
                warned = true
                self.ConfirmationRequested:Fire(LocalizeEngine('ShadowPlanesComputationMethodWarning'), trigger)
            end
        end})

    local shadowResolutions = {512, 1024, 2048, 4096}

    if not table.find(shadowResolutions, SettingsService.Shadows.ShadowMapResolution) then
        table.insert(shadowResolutions, SettingsService.Shadows.ShadowMapResolution)
    end

    self:CreatePicker(shadows, SettingsService.Shadows, 'ShadowMapResolution', LocalizeEngine('ShadowMapResolution'), CreateChoices(shadowResolutions))

    self:CreateSlider(shadows, SettingsService.Shadows, 'MaximumShadowMapDistance', 'ShadowsMaxDistanceValue',
        {Minimum = 0, Maximum = 16384, Step = 1})

    shadows.Scroll.Content.Size = LayoutVector.new(1, 0, 0, shadows.Height)
end

return table.freeze({new = VideoSettings.new})
