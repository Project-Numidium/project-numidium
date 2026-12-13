local Signal = require('scripts.omw-v2.signal')

local UI = OpenMW.UI
local MorrowindUI = UI.Morrowind
local Services = OpenMW.Services
local SettingsService = Services.SettingsService
local DisplayService = Services.DisplayService
local RenderService = Services.RenderService
local LocalizeEngine = Services.L10NService.GetContext('OMWEngine')
local LocalizeInterface = Services.L10NService.GetContext('Interface')
local LocalizeMenu = Services.L10NService.GetContext('LuaV2Title')
local Enum = OpenMW.Enum
local LayoutVector = UI.LayoutVector
local Fill = LayoutVector.new(1, 0, 1, 0)
local Layout = require('scripts.omw-v2.ui.layout')
local GridTrack = UI.GridTrack

local function CreateChoices(Values, Caption)
    local Result = {}
    for Index, Value in Values do
        local Name = if type(Value) == 'userdata' then Value.Name else tostring(Value)
        Result[Index] = {Name = Name, Value = Value, Label = Caption and Caption(Value, Index) or Name}
    end
    return Result
end

local function FormatResolution(Mode)
    return string.format('%d × %d', Mode.Width, Mode.Height)
end

local function RegisterFocus(Section, Widget)
    Section.First = Section.First or Widget
    Section.Scroll.RevealOnFocus(Widget)
    return Widget
end

local function CreateRow(Section, Height)
    local Container = UI.Frame.new()
    Container.Size = LayoutVector.new(1, 0, 0, Height)
    Container.FlexShrink = 0
    Container.Parent = Section.Body
    Section.Height += Height
    return Container
end

local VideoSettings = {}
VideoSettings.__index = VideoSettings

function VideoSettings.new()
    local self = setmetatable({}, VideoSettings)
    self.ConfirmationRequested = Signal.new()
    self.Root = UI.Frame.new()
    self.Root.Name = 'VideoPage'
    self.Root.Size = Fill
    self.Sections, self.Active = {}, nil
    self.Dropdowns = MorrowindUI.Dropdown.new(self.Root, function(Open)
        if self.Active then self.Active.Root.Enabled = not Open end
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

function VideoSettings:CreateSection(Name)
    local Tab = MorrowindUI.Button.new({FitWidthToContent = true})
    Tab.Root.Name = Name .. 'Tab'
    Tab.Label.Text = LocalizeEngine(Name)
    Tab.Root.Size = LayoutVector.new(0, 0, 0, 24)
    Tab.Root.Parent = self.Header
    local View = MorrowindUI.ScrollPanel.new()
    local Page = View.Root
    Page.GridRow = 4
    Page.Visible = false
    Page.Parent = self.Shell
    local Body = Layout.Column(View.Content, 0, UI.Insets.new(8, 2, 8, 4))
    Body.Name = Name .. 'Settings'
    local Item = {Root = Page, Body = Body, Tab = Tab, Height = 6, Scroll = View, First = nil}
    table.insert(self.Sections, Item)
    Tab.Activated:Connect(function()
        self.Dropdowns.Close(false)
        for _, Other in self.Sections do
            Other.Root.Visible = Other == Item
            Other.Tab.SetSelected(Other == Item)
        end
        self.Active = Item
        if Item.First then Item.First:Focus() end
    end)
    return Item
end

function VideoSettings:CreatePicker(Section, Group, Name, Caption, Entries, Options)
    Options = Options or {}
    local Columns = Layout.Grid(CreateRow(Section, 32),
        {GridTrack.Fraction(.52), GridTrack.Fraction(.48)},
        {GridTrack.Pixels(24)})
    Columns.GridColumnGap = 2
    MorrowindUI.Label.new(Columns, Caption)
    local Control = self.Dropdowns.Add({
        Name = Name, Parent = Columns, Choices = Entries, Size = LayoutVector.new(1, 0, 1, 0),
        Select = Options.Select or function(Value) Group[Name] = Value end,
    })

    self:UpdatePicker(Control, Group[Name], Options)
    Group:GetChangedSignal(Name):Connect(function(Value)
        self:UpdatePicker(Control, Value, Options)
    end, Control.Root)
    RegisterFocus(Section, Control.Root)
    return Control
end

function VideoSettings:UpdatePicker(Control, Value, Options)
    if Options.Format then
        local Formatted = Options.Format(Value)
        Control.SetValue(Formatted, Formatted)
    else
        Control.SetValue(Value, Options.Fallback or tostring(Value))
    end
end

function VideoSettings:CreateToggle(Section, Group, Name, Key)
    local Columns = Layout.Grid(CreateRow(Section, 28),
        {GridTrack.Pixels(60), GridTrack.Fraction(1)},
        {GridTrack.Pixels(24)})
    Columns.GridColumnGap = 8
    local Item = MorrowindUI.Button.new()
    Item.Root.Name = Name
    Item.Root.GridColumn = 1
    Item.Root.Parent = Columns
    local Caption = MorrowindUI.Label.new(Columns, LocalizeEngine(Key))
    Caption.GridColumn = 2

    local function UpdateToggleLabel(Value)
        Item.Label.Text = LocalizeInterface(if Value then 'On' else 'Off')
    end
    UpdateToggleLabel(Group[Name])
    Group:GetChangedSignal(Name):Connect(UpdateToggleLabel, Item.Root)
    Item.Activated:Connect(function() Group[Name] = not Group[Name] end)
    RegisterFocus(Section, Item.Root)
    return Item, Caption
end

function VideoSettings:CreateSlider(Section, Group, Name, Key, Range, Format)
    local Fields = Layout.Grid(CreateRow(Section, 44),
        {GridTrack.Fraction(1)},
        {GridTrack.Pixels(20), GridTrack.Pixels(1), GridTrack.Pixels(18)})
    local Caption = MorrowindUI.Label.new(Fields, '')
    local Item = MorrowindUI.Slider.new()
    Item.Root.Name = Name
    Item.Root.GridRow = 3
    Item.Root.Parent = Fields
    Item.Maximum = Range.Maximum
    Item.Minimum = Range.Minimum
    Item.Step = Range.Step

    local function UpdateSlider(Value)
        Item.Value = Value
        Caption.Text = LocalizeEngine(Key, Format and Format(Value) or {value = Value})
    end
    UpdateSlider(Group[Name])
    Group:GetChangedSignal(Name):Connect(UpdateSlider, Item.Root)
    Item.ValueChanged:Connect(function(Value) Group[Name] = Value end)
    RegisterFocus(Section, Item.Root)
    return Item, Caption
end

function VideoSettings:CreateVideoPage()
    local Video = self:CreateSection('Video')
    self.Active = Video
    Video.Root.Visible = true
    Video.Tab.SetSelected(true)
    local Modes, ByName = {}, {}
    for Index, Mode in DisplayService:GetDisplayModes() do
        local Name = FormatResolution(Mode)
        Modes[Index] = {Name = Name, Value = Name, Label = Name}
        ByName[Name] = Mode
    end
    Video.Resolution = self:CreatePicker(Video, SettingsService.Video, 'Resolution', LocalizeMenu('Resolution'), Modes, {
        Format = FormatResolution,
        Select = function(Value, Trigger)
            self.ConfirmationRequested:Fire(LocalizeEngine('ConfirmResolution'), Trigger, function()
                SettingsService.Video.Resolution = ByName[Value]
            end)
        end,
    })
    local WindowMode = Enum.WindowMode
    local ModePicker = self:CreatePicker(Video, SettingsService.Video, 'WindowMode', LocalizeEngine('WindowMode'),
        CreateChoices({WindowMode.Fullscreen, WindowMode.BorderlessFullscreen, WindowMode.Windowed}, function(_, Index)
            return LocalizeEngine(({'WindowModeFullscreen', 'WindowModeWindowedFullscreen', 'WindowModeWindowed'})[Index])
        end))
    local Sync = Enum.VSyncMode
    self:CreatePicker(Video, SettingsService.Video, 'VSyncMode', LocalizeEngine('VSync'),
        CreateChoices({Sync.Disabled, Sync.Enabled, Sync.Adaptive}, function(_, Index)
            return if Index == 3 then LocalizeEngine('VSyncAdaptive') else LocalizeInterface(if Index == 1 then 'Off' else 'On')
        end))
    Video.WindowBorder = self:CreateToggle(Video, SettingsService.Video, 'WindowBorder', 'WindowBorder')
    self:CreateToggle(Video, SettingsService.Graphics, 'PostProcessing', 'PostProcessing')
    self:CreateSlider(Video, SettingsService.Camera, 'FieldOfView', 'FieldOfViewValue',
        {Minimum = 30, Maximum = 110, Step = 1})
    if DisplayService.SupportsGammaCorrection then
        self:CreateSlider(Video, SettingsService.Video, 'Gamma', 'GammaCorrectionValue',
            {Minimum = .1, Maximum = 3, Step = .01})
    end
    MorrowindUI.Label.new(CreateRow(Video, 38), LocalizeEngine('FrameRateHint'), LayoutVector.new(1, 0, 0, 36))
    Video.Hint = MorrowindUI.Label.new(Video.Body, LocalizeEngine('WindowModeHint'), LayoutVector.new(1, 0, 0, 36))
    Video.Hint.FlexShrink = 0
    self:UpdateWindowMode(Video, SettingsService.Video.WindowMode)
    SettingsService.Video:GetChangedSignal('WindowMode'):Connect(function(Value)
        self:UpdateWindowMode(Video, Value)
    end, self.Root)
    if not Video.Resolution.Root.Enabled then Video.First = ModePicker.Root end
end

function VideoSettings:UpdateWindowMode(Video, Value)
    local Borderless = Value == Enum.WindowMode.BorderlessFullscreen
    Video.Resolution.SetEnabled(not Borderless)
    Video.WindowBorder.SetEnabled(Value == Enum.WindowMode.Windowed)
    Video.Hint.Visible = Borderless
    Video.Scroll.Content.Size = LayoutVector.new(1, 0, 0, Video.Height + (if Borderless then 38 else 0))
end

function VideoSettings:CreateDetailPage()
    local Detail = self:CreateSection('DetailLevel')
    self:CreatePicker(Detail, SettingsService.Graphics, 'TextureFiltering', LocalizeEngine('TextureFiltering'),
        CreateChoices({'Bilinear', 'Trilinear'}, function(Value) return LocalizeEngine('TextureFiltering' .. Value) end),
        {Fallback = LocalizeEngine('TextureFilteringOther')})
    self:CreatePicker(Detail, SettingsService.Graphics, 'Anisotropy', LocalizeEngine('Anisotropy'), CreateChoices({0, 2, 4, 8, 16}, function(Value)
        return if Value == 0 then LocalizeInterface('Off') else tostring(Value) .. '×'
    end))
    if RenderService:UsesDistantTerrain() then
        self:CreateSlider(Detail, SettingsService.Camera, 'ViewingDistance', 'ViewDistanceValue',
            {Minimum = 2500, Maximum = 7168, Step = 1})
    else
        self:CreateSlider(Detail, SettingsService.Camera, 'ViewingDistance', 'ViewDistanceValueCells',
            {Minimum = 2500, Maximum = 81920, Step = 1},
            function(Value) return {cells = Value / 8192} end)
    end
    Detail.Scroll.Content.Size = LayoutVector.new(1, 0, 0, Detail.Height)
end

function VideoSettings:CreateWaterPage()
    local Water = self:CreateSection('Water')
    self:CreateToggle(Water, SettingsService.Water, 'Shader', 'WaterShader')
    self:CreateToggle(Water, SettingsService.Water, 'Refraction', 'Refraction')
    self:CreateToggle(Water, SettingsService.Water, 'SunlightScattering', 'SunlightScattering')
    self:CreateToggle(Water, SettingsService.Water, 'WobblyShores', 'WobblyShores')
    self:CreatePicker(Water, SettingsService.Water, 'TextureSize', LocalizeEngine('WaterShaderTextureQuality'),
        CreateChoices({512, 1024, 2048}, function(_, Index) return LocalizeEngine(({'QualityLow', 'QualityMedium', 'QualityHigh'})[Index]) end),
        {Format = function(Value) return if Value >= 2048 then 2048 elseif Value >= 1024 then 1024 else 512 end})
    self:CreatePicker(Water, SettingsService.Water, 'ReflectionDetail', LocalizeEngine('ReflectionShaderDetail'),
        CreateChoices({0, 1, 2, 3, 4, 5}, function(_, Index)
            return LocalizeEngine('ReflectionShaderDetail' .. ({'Sky', 'Terrain', 'World', 'Objects', 'Actors', 'Groundcover'})[Index])
        end))
    self:CreatePicker(Water, SettingsService.Water, 'RainRippleDetail', LocalizeEngine('RainRippleDetail'),
        CreateChoices({0, 1, 2}, function(_, Index) return LocalizeEngine('RainRippleDetail' .. ({'Simple', 'Sparse', 'Dense'})[Index]) end))
    Water.Scroll.Content.Size = LayoutVector.new(1, 0, 0, Water.Height)
end

function VideoSettings:CreateLightsPage()
    local Lights = self:CreateSection('Lights')
    local Clustered = self:CreateToggle(Lights, SettingsService.Lighting, 'ClusteredLighting', 'LightsClusteredLighting')
    Clustered.SetEnabled(RenderService:SupportsClusteredLighting())
    local PerPixel = self:CreateToggle(Lights, SettingsService.Lighting, 'ForcePerPixelLighting', 'ForcePerPixelLighting')
    if not Clustered.Root.Enabled then Lights.First = PerPixel.Root end
    self:CreateToggle(Lights, SettingsService.Lighting, 'ParticlePointLighting', 'ParticlePointLighting')
    self:CreateToggle(Lights, SettingsService.Lighting, 'ClampLighting', 'ClampLighting')
    self:CreateToggle(Lights, SettingsService.Lighting, 'MatchSunlightToSun', 'MatchSunlightToSun')
    Lights.Falloff, Lights.FalloffLabel = self:CreateToggle(Lights, SettingsService.Lighting, 'ClassicFalloff', 'ClassicFalloff')
    self:CreatePicker(Lights, SettingsService.Lighting, 'MaxLights', LocalizeEngine('MaxLights'), CreateChoices({8, 16, 24, 32, 40, 48, 56, 64}))
    self:CreateSlider(Lights, SettingsService.Lighting, 'MaximumLightDistance', 'LightsMaximumDistanceValue',
        {Minimum = 0, Maximum = 8192, Step = 1})
    self:CreateSlider(Lights, SettingsService.Lighting, 'LightRadiusMultiplier', 'LightRadiusMultiplierValue',
        {Minimum = 1, Maximum = 5, Step = .01})
    Lights.Brightness, Lights.BrightnessLabel = self:CreateSlider(Lights, SettingsService.Lighting, 'MinimumInteriorBrightness',
        'LightsMinimumInteriorBrightnessValue',
        {Minimum = 0, Maximum = 1, Step = .01})

    for _, Setting in {'ClusteredLighting', 'ClassicFalloff'} do
        SettingsService.Lighting:GetChangedSignal(Setting):Connect(function()
            self:UpdateLightControls(Lights)
        end, Lights.Root)
    end
    self:UpdateLightControls(Lights)

    local Reset = MorrowindUI.Button.new()
    Reset.Root.Name = 'ResetLighting'
    Reset.Root.Size = LayoutVector.new(0, 108, 0, 24)
    Reset.Root.Parent = CreateRow(Lights, 24)
    Reset.Label.Text = LocalizeInterface('Reset')
    RegisterFocus(Lights, Reset.Root)
    Reset.Activated:Connect(function()
        self.ConfirmationRequested:Fire(LocalizeEngine('LightingResetToDefaults'), Reset.Root, function()
            SettingsService.Lighting:ResetToDefaults()
        end)
    end)
    Lights.Scroll.Content.Size = LayoutVector.new(1, 0, 0, Lights.Height)
end

function VideoSettings:UpdateLightControls(Lights)
    local Clustered = SettingsService.Lighting.ClusteredLighting
    Lights.Falloff.Root.Visible = not Clustered
    Lights.FalloffLabel.Visible = not Clustered

    local ShowBrightness = Clustered or not SettingsService.Lighting.ClassicFalloff
    Lights.Brightness.Root.Visible = ShowBrightness
    Lights.BrightnessLabel.Visible = ShowBrightness
end

function VideoSettings:CreateShadowsPage()
    local Shadows = self:CreateSection('Shadows')
    for _, Name in {'ActorShadows', 'PlayerShadows', 'TerrainShadows', 'ObjectShadows', 'IndoorShadows'} do
        self:CreateToggle(Shadows, SettingsService.Shadows, Name, Name)
    end
    local Warned = false
    self:CreatePicker(Shadows, SettingsService.Shadows, 'ComputeSceneBounds', LocalizeEngine('ShadowPlanesComputationMethod'),
        CreateChoices({'bounds', 'primitives', 'none'}, function(_, Index)
            return LocalizeEngine('ShadowPlanesComputationMethod' .. ({'Bounds', 'Primitives', 'None'})[Index])
        end), {Select = function(Value, Trigger)
            SettingsService.Shadows.ComputeSceneBounds = Value
            if Value == 'primitives' and not Warned then
                Warned = true
                self.ConfirmationRequested:Fire(LocalizeEngine('ShadowPlanesComputationMethodWarning'), Trigger)
            end
        end})
    local ShadowResolutions = {512, 1024, 2048, 4096}
    if not table.find(ShadowResolutions, SettingsService.Shadows.ShadowMapResolution) then
        table.insert(ShadowResolutions, SettingsService.Shadows.ShadowMapResolution)
    end
    self:CreatePicker(Shadows, SettingsService.Shadows, 'ShadowMapResolution', LocalizeEngine('ShadowMapResolution'), CreateChoices(ShadowResolutions))
    self:CreateSlider(Shadows, SettingsService.Shadows, 'MaximumShadowMapDistance', 'ShadowsMaxDistanceValue',
        {Minimum = 0, Maximum = 16384, Step = 1})
    Shadows.Scroll.Content.Size = LayoutVector.new(1, 0, 0, Shadows.Height)
end

return table.freeze({new = VideoSettings.new})
