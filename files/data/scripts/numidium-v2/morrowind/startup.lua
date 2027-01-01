local Startup = {}
local startingCell = 'Esm3ExteriorCell:-2:-9'
Startup.Dialogs = require('scripts.numidium-v2.morrowind.ui.dialogs')

function Startup.StartLoading()
    local LoadingScreen = require('scripts.numidium-v2.morrowind.ui.loading_screen')
    local loading = LoadingScreen.new()

    loading:Mount()

    local Services = Numidium.Services

    if Services.LoadingService.SkipMenu then
        return
    end

    local logo = Services.L10NService:GetFallbackString('Movies_Company_Logo')

    if logo ~= '' then
        loading:PlayStartupVideo('video/' .. logo)
    end
end

function Startup.StartControls()
    local PlayerControls = require('scripts.numidium-v2.morrowind.player_controls')
    local Camera = require('scripts.numidium-v2.morrowind.camera')
    local controls = PlayerControls.new()
    local camera = Camera.new()

    Numidium.Services.CameraService.LookInput:Connect(function(input)
        camera:OnLookInput(input)
    end)

    Numidium.Services.PlayerControlService.InputStep:Connect(function(state)
        camera:OnInputStep(state)
        controls:OnInputStep(state, camera)
    end)
end

-- Native windows can open without a Luau input capture.
local function WatchNativeMenus()
    local Services = Numidium.Services
    local wasOpen = false
    local pause

    Services.RunService.PreRender:Connect(function()
        local open = Services.UIService:IsNativeUIActive()

        if open == wasOpen then
            return
        end

        wasOpen = open

        if open then
            pause = Services.TimeService:Pause()
        elseif pause then
            pause:Release()
            pause = nil
        end
    end)
end

Startup.LightOverrides = require('scripts.numidium-v2.morrowind.lanterns')
Startup.FoliagePatterns = table.freeze({
    'leaf', 'leav', 'frond', 'grass', 'fern', 'kresh', 'tx_flora_', 'tx_bc_moss', 'tx_tree_ash',
})

Startup.LightingProfile = table.freeze({
    -- Keep world-space lighting opt-in for existing profiles.
    WorldBounce = 0.7,
    BounceQuality = 0,
    Exposure = 1.1,
    AmbientOcclusion = 0.55,
    ContactShadows = 0.28,
    ShadowSoftness = 0.7,
    SunScattering = 0.65,
    SkyLight = 0.48,
})

local enhanced = table.clone(Startup.LightingProfile)

for key, value in {
    Twilight = 0.94,
    TwilightWarmth = 0.91,
    NightDarkness = 0.68,
    Moonlight = 0.68,
    LocalLightBoost = 0.72,
    ShaftContrast = 0.82,
    CloudRim = 0.86,
    SplitTone = 0.64,
    AdaptationLimit = 1.36,
    SunGlare = 0.48,
    LensFlare = 0.12,
    EyeAdaptation = 0.32,
    AirScattering = 0.5,
    VolumetricFog = 0.21,
    SunShafts = 0.62,
    CloudShadows = 0.38,
    CloudLighting = 0.86,
    CloudCoverage = 0.42,
    CloudDensity = 0.56,
    CloudAltitude = 13500,
    VolumeQuality = 2,
    Spotlights = 1,
    SpotShadowCount = 1,
    LocalScattering = 0.65,
    VolumeShadows = 0.88,
    Anisotropy = 0.45,
    InteriorScattering = 0.35,
    GroundMist = 0.26,
    RiverMist = 0.39,
    MistHeight = 0.58,
    MistTurbulence = 0.62,
    MistDispersion = 0.58,
    MistSpeed = 0.46,
    MistCoverage = 0.54,
    MoonShafts = 0.6,
    UnderwaterShafts = 0.62,
    LightVolumes = 0.7,
    CloudQuality = 1,
    Wetness = 0.82,
    Puddles = 0.55,
    MaterialResponse = 0.62,
    Parallax = 0.38,
    LeafTransmission = 0.53,
    WindResponse = 0.48,
    FoliageLight = 0.45,
    Reflections = 0.64,
    ReflectionProbe = 0.53,
    BounceQuality = 2,
    BounceScattering = 0.3,
    IndirectLight = 0.42,
    Irradiance = 0.24,
    TraceQuality = 1,
    OcclusionRadius = 32,
    OcclusionSlices = 3,
    ContactLength = 19,
    Penumbra = 0.76,
    TemporalAA = 0.82,
    EdgeSmoothing = 0.22,
    Sharpness = 0.26,
    ReflectionDetail = 2,
    WaveStrength = 0.78,
    WaterAbsorption = 0.52,
    ReflectionBlur = 0.28,
    Underwater = 0.65,
    EnvironmentBlend = 1,
    Exposure = 1.52,
    Filmic = 1,
    Contrast = 1.05,
    Saturation = 1.22,
    Temperature = -0.12,
    ShadowLift = 0.34,
    BounceLight = 0.55,
    SpecularResponse = 0.7,
    AerialPerspective = 0.55,
    HeightFog = 0.27,
    EmissiveBoost = 1.8,
    Bloom = 0.19,
    BloomThreshold = 0.8,
    BloomRadius = 0.78,
} do
    enhanced[key] = value
end

Startup.EnhancedLighting = table.freeze(enhanced)

function Startup.ShaderTheme()
    local constants = require('scripts.numidium-v2.morrowind.ui.constants')
    local colors = Numidium.Colors

    return {
        Title = 'Morrowind',
        Panel = colors:FromHex('#100f0c'),
        Text = constants.HeaderColor,
        Accent = constants.TextColor,
        Track = colors:FromHex('#33291b'),
        Line = colors:FromHex('#80623d'),
        Selected = colors:FromHex('#553d23'),
        Play = function() Numidium.Services.SoundService.playSound('Menu Click') end,
    }
end

function Startup.StartWorldUI()
    local WindowLayouts = require('scripts.numidium-v2.morrowind.ui.window_layouts')

    WindowLayouts.ImportPreferences()

    if Numidium.Services.RunService.IsPrivate then
        local Console = require('scripts.numidium-v2.morrowind.ui.console')
        local console = Console.new()

        console:Mount()
    end

    if Numidium.MorrowindServices and Numidium.MorrowindServices.WeatherService then
        local WeatherController = require('scripts.numidium-v2.morrowind.weather_controller')
        local weather = WeatherController.new()

        weather:Mount()
    end

    local ActivationSounds = require('scripts.numidium-v2.morrowind.activation_sounds')

    ActivationSounds.Mount()

    if Numidium.Services.AnimationService then
        local AnimationController = require('scripts.numidium-v2.morrowind.animation_controller')
        local animations = AnimationController.new()

        animations:Mount()
    end

    local WorldTooltip = require('scripts.numidium-v2.morrowind.ui.tooltips.world')
    local tooltip = WorldTooltip.new()

    tooltip:Mount()

    local MapController = require('scripts.numidium-v2.morrowind.map_controller')
    local HUD = require('scripts.numidium-v2.morrowind.ui.hud.controller')
    local mapController = MapController.new()
    local panels = Numidium.UI.Frame.new()
    panels.Name = 'GameplayPanels'
    panels.Size = Numidium.UI.LayoutVector.new(1, 0, 1, 0)
    panels.Parent = Numidium.UI.Root

    local hud = HUD.new(mapController, panels)

    hud:Mount()

    local InventoryController = require('scripts.numidium-v2.morrowind.ui.inventory.controller')
    local inventory = InventoryController.new(mapController, panels)

    inventory:Mount()

    local Journal = require('scripts.numidium-v2.morrowind.ui.journal')
    local journal = Journal.new()
    journal:Mount()

    local RestDialog = require('scripts.numidium-v2.morrowind.ui.rest_dialog')
    local rest = RestDialog.new()

    rest:Mount()

    local JailDialog = require('scripts.numidium-v2.morrowind.ui.jail_dialog')
    JailDialog.Mount()

    local Dialogue = require('scripts.numidium-v2.morrowind.ui.dialogue')
    local dialogue = Dialogue.new()

    dialogue:Mount()

    if Numidium.MorrowindServices and Numidium.MorrowindServices.CombatService then
        local CombatFeedback = require('scripts.numidium-v2.morrowind.combat_feedback')
        CombatFeedback.Mount()
    end

    if Numidium.Services.TimeService then
        local Music = require('scripts.numidium-v2.morrowind.music')
        local music = Music.new()

        WatchNativeMenus()
        music:Mount()
    end
end

function Startup.StartPauseMenu()
    local PauseMenu = require('scripts.numidium-v2.morrowind.ui.pause_menu')
    local menu = PauseMenu.new()

    menu:Mount()
end

function Startup.Initialize()
    Numidium.Services.NetworkService:SetStartingCell(startingCell)
end

function Startup.StartTitle()
    local TitleScreen = require('scripts.numidium-v2.morrowind.ui.title_screen')
    local title = TitleScreen.new(startingCell)

    title:Mount()
    return title
end

return table.freeze(Startup)
