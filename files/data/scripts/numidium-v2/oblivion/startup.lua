local Services = Numidium.Services
local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Startup = {}

local movies = table.freeze({
    'video/bethesda softworks HD720p.bik',
    'video/2k games.bik',
    'video/game studios.bik',
    'video/Oblivion Legal.bik',
})

function Startup.StartLoading()
    local Loading = Services.LoadingService
    Loading:UseLoadingLayer()

    local Theme = require('scripts.numidium-v2.oblivion.ui.theme')
    local background = UI.ImageLabel.new()
    background.Size = LayoutVector.new(1, 0, 1, 0)
    background.Source = Theme.Background
    background.Parent = UI.Root

    local progress = UI.TextLabel.new()
    progress.Name = 'LoadingProgress'
    progress.Size = LayoutVector.new(1, 0, 0.24, 0)
    progress.Position = LayoutVector.new(0, 0, 0.70, 0)
    progress.TextAlignH = Numidium.Enum.Alignment.Center
    progress.TextAlignV = Numidium.Enum.Alignment.Center
    progress.TextColor = Theme.Normal
    progress.Visible = false
    progress.Parent = background

    Services.RunService.EngineReady:Connect(function()
        local Localize = Services.L10NService.GetContext('LuaV2Title')

        Loading.ProgressChanged:Connect(function()
            local width, height = UI.GetViewportSize()

            progress.TextSize = math.max(12, math.round(math.min(width / 1280, height / 960) * 28))
            progress.Visible = true
            progress.Text = string.format('%s  %d%%\n%s', Loading.Label, math.round(Loading.Progress * 100),
                Localize('CancelLoading'))
        end)
        Loading.LoadingFinished:Connect(function() progress.Visible = false end)
    end)

    if Loading.SkipMenu then
        return
    end

    local VideoSequence = require('scripts.numidium-v2.ui.video_sequence')
    local video = UI.VideoFrame.new()
    video.Name = 'StartupVideo'
    video.Size = background.Size
    video.ZIndex = 1
    video.Parent = UI.Root

    background.Source = 'black'

    local sequence = VideoSequence.new(video, movies, function()
        video:Destroy()
        background.Source = Theme.Background
    end)
    sequence:Play()

    if sequence.Playing then
        Loading.LoadingFrame:Connect(function() sequence:Update() end, video)
        Loading:WaitForStartupVideo(video)
    end
end

function Startup.Initialize()
    local Theme = require('scripts.numidium-v2.oblivion.ui.theme')
    Theme.Initialize()

    -- The world HUD also runs with custom movement controllers.
    local actions = Services.InputActionService
    if actions and actions.RegisterAction then
        actions:RegisterAction('Oblivion.Inventory', 'Key:Tab', 'Button:east')
    end

    if Services.NetworkService then
        local Session = require('scripts.numidium-v2.oblivion.session')
        Services.NetworkService:SetStartingCell(Session.StartingCell)
    end
end

function Startup.StartControls()
    if Services.CameraService and Services.PlayerControlService then
        local PlayerControls = require('scripts.numidium-v2.oblivion.player_controls')
        local controls = PlayerControls.new()

        controls:Mount()
    end
end

function Startup.StartPauseMenu()
    if Services.NetworkService then
        local PauseMenu = require('scripts.numidium-v2.oblivion.ui.pause_menu')
        local menu = PauseMenu.new()

        menu:Mount()
    end
end

Startup.FoliagePatterns = table.freeze({
    'trees/', 'flora/', 'plants/', 'grass/', 'leaf', 'leav', 'frond',
})

Startup.LightingProfile = table.freeze({
    -- Extend the room lights beyond the authored cutoff without changing their colours.
    InteriorFill = 1.3,
    InteriorFloor = 0.105,
    WorldBounce = 1.75,
    BounceQuality = 2,
    BounceScattering = 0.42,
    VolumeQuality = 1,
    LocalScattering = 0.32,
    InteriorScattering = 0.25,
    VolumeShadows = 0.7,
    InteriorReach = 1.55,
    LightRadiusScale = 1,
    QuadraticAttenuation = 16,
    FlickerMovement = 8,
    Spotlights = 1,
    SpotShadowCount = 2,
    Exposure = 1.35,
    Filmic = 0.55,
    Temperature = 0.055,
    Saturation = 1.08,
    EyeAdaptation = 0.18,
    SpecularResponse = 0.5,
    ShadowLift = 0.16,
    Bloom = 0.12,
    BloomThreshold = 0.8,
    BloomRadius = 0.6,
    AmbientOcclusion = 0.5,
    ContactShadows = 0.32,
    ShadowSoftness = 0.8,
    SunScattering = 0.75,
    SkyLight = 0.55,
})

local enhanced = table.clone(Startup.LightingProfile)

for key, value in {
    SunGlare = 0.32,
    LensFlare = 0.08,
    EyeAdaptation = 0.23,
    AirScattering = 0.34,
    VolumetricFog = 0.19,
    SunShafts = 0.45,
    CloudShadows = 0.32,
    CloudLighting = 0.55,
    CloudCoverage = 0.48,
    CloudDensity = 0.52,
    CloudAltitude = 16000,
    BounceQuality = 3,
    VolumeQuality = 2,
    LocalScattering = 0.56,
    VolumeShadows = 0.9,
    Anisotropy = 0.35,
    InteriorScattering = 0.42,
    GroundMist = 0.14,
    RiverMist = 0.24,
    MistHeight = 0.36,
    MistTurbulence = 0.44,
    MistDispersion = 0.6,
    MistSpeed = 0.38,
    MistCoverage = 0.45,
    MoonShafts = 0.42,
    UnderwaterShafts = 0.52,
    LightVolumes = 0.8,
    CloudQuality = 1,
    Wetness = 0.7,
    Puddles = 0.44,
    MaterialResponse = 0.51,
    Parallax = 0.3,
    LeafTransmission = 0.55,
    WindResponse = 0.42,
    FoliageLight = 0.5,
    Reflections = 0.45,
    ReflectionProbe = 0.46,
    IndirectLight = 0.45,
    Irradiance = 0.22,
    TraceQuality = 1,
    OcclusionRadius = 22,
    OcclusionSlices = 4,
    ContactLength = 13,
    Penumbra = 0.58,
    TemporalAA = 0.74,
    EdgeSmoothing = 0.32,
    Sharpness = 0.19,
    ReflectionDetail = 2,
    WaveStrength = 0.62,
    WaterAbsorption = 0.38,
    ReflectionBlur = 0.19,
    Underwater = 0.48,
    -- Preserve the cool stone midtones and keep daylight through grates readable.
    AmbientOcclusion = 0.48,
    Exposure = 1.28,
    Filmic = 0.8,
    Contrast = 1,
    Saturation = 1.13,
    Temperature = 0.02,
    ShadowLift = 0.30,
    BounceLight = 0.32,
    SpecularResponse = 0.65,
    AerialPerspective = 0.32,
    HeightFog = 0.18,
    EmissiveBoost = 1.4,
    Bloom = 0.11,
    BloomThreshold = 0.85,
    BloomRadius = 0.72,
} do
    enhanced[key] = value
end

Startup.EnhancedLighting = table.freeze(enhanced)

function Startup.ShaderTheme()
    local theme = require('scripts.numidium-v2.oblivion.ui.theme')
    local colors = Numidium.Colors

    return {
        Title = 'Oblivion',
        TextScale = 0.82,
        Paper = theme.Paper.Source,
        Panel = colors:FromHex('#f8e5c2'),
        Text = colors:FromHex('#452616'),
        Accent = theme.Normal,
        Track = colors:FromHex('#e1c499'),
        Line = colors:FromHex('#976236'),
        Selected = colors:FromHex('#cfa87a'),
        Play = function(cancel) theme.PlaySound(if cancel then theme.Sounds.Cancel else theme.Sounds.Accept) end,
    }
end

function Startup.StartWorldUI()
    local HUD = require('scripts.numidium-v2.oblivion.ui.hud')
    local hud = HUD.new()

    hud:Mount()
end

function Startup.StartTitle()
    local TitleScreen = require('scripts.numidium-v2.oblivion.ui.title_screen')
    local title = TitleScreen.new()

    if Services.NetworkService and Services.PlayerControlService and Services.CameraService then
        title:BindSession(Services.NetworkService)
    end

    title:Mount(Services.LoadingService.SkipMenu)
    return title
end

return table.freeze(Startup)
