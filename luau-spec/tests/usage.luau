--!strict

local function _performance()
    local service = Numidium.Services.PerformanceService
    if service then
        service:SetMonitoring(true, true, true)
        local snapshot: PerformanceSnapshot = service:GetSnapshot()
        local frame: number? = snapshot.FrameTimes[1]
        local gpu: number? = snapshot.GPU
        service:SetMonitoring(false, false, false)
        return frame, gpu
    end
    return nil, nil
end

local function _windowLayout(window: TitledWindow)
    local ui = Numidium.Services.UIService
    local name = "Example.Tools.Inspector"
    local x, y, width, height, maximized = ui:GetWindowBounds(name)
    if not maximized then
        ui:SetWindowBounds(name, x or 0, y or 0, width or 0.4, height or 0.5)
    end
    local expanded: boolean = ui:ToggleMaximized(name)
    window.UseSavedBounds(name)
    return expanded
end

local function _serverServices(actor: Actor, placement: WorldObject)
    local equipment, items = Numidium.Services.EquipmentService, Numidium.Services.ItemService
    if equipment and items and items.RegisterProperty and items.SetProperty then
        items:RegisterProperty("Example.Quality", "Number")
        local item = equipment:GetOccupant(actor, "Helmet")
        if item then
            items:SetProperty(item, "Example.Quality", 1)
            local _quality: ItemProperty? = items:GetProperty(item, "Example.Quality")
        end
    end
    local references = Numidium.Services.ReferenceService
    if references then
        local snapshot: ReferenceSnapshot? = references:Resolve(placement.Id, actor)
        if snapshot then
            local _position: Vector3 = snapshot.Position
        end
    end
    local navigation = Numidium.Services.NavigationService
    if navigation and navigation:HasLinkedPoints(placement) then
        navigation:SetLinkedPathPointsEnabled(placement, true)
    end
    local movement = Numidium.Services.ActorMovementService
    if movement then
        movement:MoveRelative(actor, Numidium.Vector3.new(0, 1, 0), 0.05)
    end
    local game = Numidium.MorrowindServices
    if game and game.ActorService then
        game.ActorService:SetPackage(actor, "Idle")
    end
    local oblivion = Numidium.OblivionServices
    if oblivion then
        local service: OBScriptService? = oblivion.OBScriptService
        print(service)
    end
end

local function _actorStats(actor: Actor)
    local physics = Numidium.Services.PhysicsService
    local combat = assert(Numidium.MorrowindServices).CombatService

    if physics then
        local options: RaycastOptions = { Observer = actor, IgnoreActors = false, Exclude = { actor } }
        local origin = actor.Position
        local destination = origin + actor.Transform.ForwardVector * 128
        local hit = physics:Spherecast(origin, destination, 5, options)
        print(hit, physics:Capsulecast(origin, destination, 4, 16, options))
    end

    if combat and combat.RequestCast then
        combat:RequestCast("bolt")
    end

    local stats = assert(actor.Morrowind).Stats
    local sneak = assert(stats.Skills.Sneak)
    local strength = assert(stats.Attributes.Strength)
    local changed: Connection = sneak.Changed:Connect(function()
        print(sneak.Progress, sneak.Modified, stats.LevelProgress, stats.CanLevelUp)
    end)

    stats:SetReplicationScope(Numidium.Enum.ReplicationScope.Owner)
    stats.Health.Current = stats.Health.Maximum
    strength.Base = 50
    sneak:Use()
    sneak:AddExperience(0.25)
    changed:Disconnect()
end

local function _transform(node: SceneNode, actor: Actor)
    local delta: Vector3 = (actor.Position - node.Position) * 0.5
    local scaled: Vector3 = 2 * delta
    print(-scaled, scaled / 2)
    local yaw = Numidium.Quaternion.FromEulerAngles(0, 0, math.pi)
    local direction: Vector3 = yaw * delta.Unit
    local rotation: Quaternion = actor.Rotation * yaw
    local offset = Numidium.Transform.new(delta, rotation)
    node.Transform = actor.Transform * offset
    local point: Vector3 = node.Transform * direction
    print(point.Magnitude, node.Transform:ToObjectSpace(actor.Transform).Position)
end

local function _loading(services: Services)
    local loading = assert(services.LoadingService)
    loading:UseLoadingLayer()
    if not loading.SkipMenu then
        local video = Numidium.UI.VideoFrame.new()
        video.Parent = Numidium.UI.Root
        video.Source = "video/company.bik"
        video.Stretch = false
        loading:WaitForStartupVideo(video)
    end
    loading.ProgressChanged:Connect(function()
        local stage: LoadingStage = loading.Stage
        local progress: number = loading.Progress
        print(stage == Numidium.Enum.LoadingStage.Records, progress, loading.FileName)
    end)
    loading.LoadingFrame:Connect(function(elapsed: number)
        print(loading.Background, elapsed)
    end)
    local ready = assert(services.RunService.EngineReady)
    ready:Connect(function()
        print(services.MenuService)
    end)
end

local function _interview(services: Services)
    assert(services.L10NService and services.SoundService)
    local question: string = services.L10NService:GetFallbackString("Question_1_Question")
    print(question)
    local started: boolean = services.SoundService:PlaySoundFile("sound/fx/ui/menu/ui_menu_ok.wav")
    print(started)
    services.SoundService.PlayVoice("vo/misc/chargen qa1.wav")
    services.SoundService.StopVoice()
end

local function _classDetails(records: MorrowindRecords)
    local classes: { ClassRecord } = records.Classes:GetAll()

    for _, record in classes do
        print(record.RecordId, record.Name, record.Specialization, record.FavoriteAttributes[1])
        print(record.MajorSkills[1], record.MinorSkills[1])
    end
end

local function _createMagic(records: MorrowindRecords, actor: Actor, combat: CombatService)
    local spells = records.Spells
    local effect = records.MagicEffects:Get("RestoreHealth")

    if effect and spells.CreateDraft and spells.Create and combat.LearnSpell then
        local draft: SpellDraft = spells:CreateDraft()
        draft.Name = "Restoring Light"
        draft.Cost = 10
        draft.Effects:Add(effect, { Duration = 5, Min = 2, Max = 4 })

        local spell: SpellRecord = spells:Create(draft)
        combat:LearnSpell(actor, spell)
    end
end

local function _itemTooltip(root: Frame, item: Widget)
    local tooltip = Numidium.UI.Morrowind.Tooltip.new(root)
    tooltip:Bind(item, function(content: Frame)
        content.Name = item.Name
    end)
    tooltip:Show(item)
    tooltip:Hide()
end

local function _captureDialog(root: Frame, focus: Widget)
    local ui = Numidium.Services.UIService
    local capture = ui:CaptureInput(root, {
        InitialFocus = focus,
        CursorMode = Numidium.Enum.CursorMode.Confined,
        Pause = true,
    })
    local selected: Widget? = ui:GetFocusedWidget()
    print(selected, ui:IsPaused(), ui:IsInputCaptured(), ui:IsNativeUIActive())
    capture:Release()
end

local function _sampleControls(services: Services)
    local input = services.InputActionService
    local controls = assert(services.PlayerControlService)

    controls.InputStep:Connect(function(state: ControlState)
        controls:RequestMovement({
            Forward = -input:GetValue("MoveForwardBackward"),
            Right = input:GetValue("MoveLeftRight"),
            Run = input:IsPressed("Run"),
            Jump = input:WasPressed("Jump"),
            Sneak = state.Sneaking,
        })
    end)
    local physics = services.PhysicsService
    if physics then
        local from = Numidium.Vector3.new(0, 0, 128)
        local to = Numidium.Vector3.Zero
        local overlap: boolean = physics:OverlapsCapsule(from, 10, 80)
        local ray = physics:Raycast(from, to)
        local segment: Ray = Numidium.Ray.new(from, to - from)
        local visual: RaycastOptions = { Visual = true, IgnoreActors = true }
        local hit: RaycastResult? = physics:Raycast(segment, visual)
        if hit then
            local object: WorldObject? = hit.Object
            print(object, hit.Distance, hit.Normal:Dot(segment.Direction), segment.Destination)
        end
        local render = services.RenderService
        if render then
            local point = render:WorldPointFromViewport(0.5, 0.5, 200)
            local viewport: Vector2? = if point then render:ViewportPointFromWorld(point) else nil
            print(viewport)
        end
        local sphere = physics:Spherecast(from, to, 10)
        local capsule = physics:Capsulecast(from, to, 10, 80)
        if ray and sphere and capsule then
            print(overlap, ray.Fraction, sphere.Position.Z, capsule.Normal.Z)
        end
    end
    local movement = services.MovementService
    if movement and movement.RegisterValidator then
        movement.RegisterValidator(movement, function(id, request)
            return id ~= "" and request.Forward <= 1
        end)
    end
end

local activation = Numidium.Services.ActivationService
local register = activation and activation.RegisterHandler
if activation and register then
    register(activation, function(context: ActivationContext): "Reject"?
        if context.TargetType == "Door" then
            return "Reject"
        end
        return nil
    end)
end
local request = activation and activation.Request
if activation and request and activation.Resolved then
    activation.Resolved:Connect(function(result: ActivationResult)
        print(result.TargetId, result.Result)
    end)
    request(activation, "example")
end

local players = Numidium.Services.PlayerService
local world = Numidium.Services.WorldService
local records = Numidium.Services.RecordService
if records then
    local record = records:GetByEditorId("SKIL", "SkillAthletics")
    if record and record:IsA("TES4SkillRecord") then
        local skill = record :: TES4SkillRecord
        local message: string? = skill.ExpertMessage
        local usage: number = skill.UseValue1
        print(skill.SkillName, message, usage)
    end
end
if players and world and records then
    for _, player in players:GetPlayers() do
        local actor = player.Actor
        if actor then
            local object: Object = actor
            local sound = Numidium.Services.SoundService
            if sound and actor.Animator then
                local started: boolean = sound:PlaySoundOn("Item Weapon Shortblade Up", actor)
                print(started)
            end
            local replication = Numidium.Services.ReplicationService
            if replication and Numidium.Services.RunService.Role == "Server" then
                replication:SetVisibilityRule(actor, function(viewer: Player)
                    return viewer == player
                end)
                actor:SetAttribute("Quest", 1, Numidium.Enum.ReplicationScope.Owner)
                local event = replication:CreateEvent("Example")
                event.OnServerEvent:Connect(function(sender: Player, ...: any)
                    event:FireClient(sender, actor)
                end)
            end
            local character: Character = player.Character
            print(object:IsA("Actor"), character.Id, actor.Position.X)
            local animator = actor.Animator
            local animationService = Numidium.Services.AnimationService
            if animator and animationService and animationService.BlendMask and animator:HasAnimation("idle") then
                local track = animator:LoadAnimation("idle")
                track.BlendMask = animationService.BlendMask.UpperBody
                track.KeyReached:Connect(function(key) print(key) end)
                track:Play()
                track:Stop()
                animator:LookAt(nil)
            end
            local record = actor.Record
            if record then
                local symmetric: {number}? = record.SymmetricShapeWeights
                local asymmetric: {number}? = record.AsymmetricShapeWeights
                print(records:GetRecord(record.RecordId), symmetric, asymmetric)
            end
        end
    end
    for _, cell in world:GetCells() do
        for _, child in cell:GetChildren() do
            print(child.Name, child:GetAttribute("visible"), child.Parent)
        end
    end
end

local session = Numidium.Services.MultiplayerService
if session then
    local private: boolean = session.IsPrivate
    print(private, session.WorldId)
end
local _returnToTitle: () -> () = assert(Numidium.Services.MenuService).ReturnToTitle

local run = Numidium.Services.RunService
if run.Role == "Server" and run.Heartbeat then
    run.Heartbeat:Connect(function(seconds: number)
        print(seconds)
    end)
end
if run.Stopping then
    run.Stopping:Connect(function()
        print("Stopped")
    end)
end

local words = string.split("one,two")
table.insert(words, "three")
table.insert(words, 1, "zero")
local joined: string = table.concat(words, " ")
local co = coroutine.create(function()
    print(utf8.len(joined), os.date("*t"), math.random(1, #words))
end)
coroutine.resume(co)

local frame: Frame = Numidium.UI.Frame.new()
local flex: Flex = Numidium.UI.Flex.new()
frame.Parent = flex
frame.Cursor = Numidium.Services.CursorService.DefaultCursor

local message: TextLabel = Numidium.UI.TextLabel.new()
message.MinWidth = 80
message.MaxWidth = 400
message.MinHeight = 22
message.MaxHeight = nil
message.FitWidthToContent = true
message.FitHeightToContent = true
message.TextWrapped = true
message.Parent = frame

local alignment: Alignment = Numidium.Enum.Alignment.Center
flex.FlexAlignItems = alignment
local index: number = alignment.Value
print(index)

local connection: Connection = frame.PointerDown:Connect(function(e: InputEvent)
    print(e.X)
end, frame)
connection:Disconnect()

local page: ScriptSettingsPage = Numidium.UI.ScriptSettingsPage.new()
local pages: { ScriptSettingsPageInfo } = assert(Numidium.Services.ScriptSettingsService):GetPages()
if #pages > 0 then
    page.PageId = pages[1].Id
end

local service: CursorService = Numidium.Services.CursorService
local options: CursorOptions = {
    Source = "textures/tx_cursor.dds",
    Size = { X = 32, Y = 32 },
    Hotspot = { X = 7, Y = 0 },
}
service.DefaultCursor = service:RegisterCursor(options)

local size: PixelVector = Numidium.Services.FontService:MeasureText("test")
print(size.X)

local shaders = Numidium.Services.ShaderService
local lighting = assert(Numidium.Services.LightingService)
local profile = lighting:GetProfile()
if profile then
    profile.Filmic = 1
    profile.Bloom = 0.2
    profile.OcclusionRadius = 32
    profile.ReflectionDetail = 2
    profile.EdgeSmoothing = 0.7
    profile.Sharpness = 0.18
    profile.TemporalAA = 0.7
    profile.EnvironmentBlend = 1
    profile.CloudQuality = 2
    profile.Wetness = 0.8
    profile.TraceQuality = 2
    profile.IndirectLight = 0.4
    profile.VolumetricFog = 0.35
    profile.Spotlights = 1
    profile.SpotShadowCount = 1
    lighting:SetLightOverrides({{
        Model = "l/lamp.nif", Type = "Spot", Direction = Numidium.Vector3.new(0, 0, -1),
        Offset = Numidium.Vector3.new(0, 0, -12), InnerAngle = 28, OuterAngle = 60,
        Intensity = 2, AmbientSpill = 0.15, CastShadows = true,
    }, {RecordId = "exception", Type = "Point"}})
    lighting:SetLightOverrides(nil)
    profile.VolumeQuality = 4
    profile.LocalScattering = 0.6
    profile.RiverMist = 0.4
    profile.MistHeight = 0.58
    profile.MistTurbulence = 0.62
    profile.MistDispersion = 0.58
    profile.MistSpeed = 0.46
    profile.MistCoverage = 0.54
    profile.LightVolumes = 0.8
    lighting:SetLightVolumes({{
        Start = Numidium.Vector3.new(0, 0, 100),
        Finish = Numidium.Vector3.new(15, 0, 0),
        Radius = 10,
        Color = Numidium.Vector3.new(1, 0.8, 0.6),
        Density = 0.4,
    }})
    profile.SunGlare = 0.5
    profile.NightDarkness = 0.6
    profile.Moonlight = 0.7
    profile.ShaftContrast = 0.8
    profile.AdaptationLimit = 1.3
    lighting:SetEnvironment({Exposure = 0.95, Temperature = -0.1, Twilight = 0.2, NightDarkness = 0.6, Moonlight = 0.5})
    print(lighting:GetResolvedProfile())
    lighting:SetEnvironment(nil)
    lighting:SetProfile(profile)
end
if shaders then
    local effects: { ShaderEffect } = shaders:GetEffects(false)
    local passes: { ShaderPass } = {}
    if #effects > 0 and effects[1].Stage then
        table.insert(passes, { Id = effects[1].Id, Values = {} })
    end
    shaders:SetChain(passes)
    local total: number?, times: { number } = shaders:GetTimings()
    print(total, times[1])
end

local function _gameHierarchy(object: Object)
    if object:IsA("OblivionActor") then
        local actor = object :: OblivionActor
        local health: number? = actor.Life.Health
        local target: OblivionActor? = actor.Combat.Target
        local package: TES4PackageRecord? = actor.AI.CurrentPackage
        local equipment = actor.Equipment
        local helmet: OblivionItem? = if equipment then equipment.Head else nil
        print(target, package, helmet)
        local rank: number = actor.Skills.Acrobatics.Rank
        actor.Life:GetPropertyChangedSignal("Health"):Connect(function()
            print(actor.Life.Health, actor.Life.IsDead)
        end)
        print(health, rank, actor.AI.CurrentPackageId, actor.Movement.IsRunning, actor.Factions:GetRank("guild"))
    elseif object:IsA("MorrowindActor") then
        local actor = object :: MorrowindActor
        print(actor.Stats.Health.Current, actor.Reputation, actor.FactionRanks)
    end
    if object:IsA("OblivionNPC") then
        local npc = object :: OblivionNPC
        local record: TES4NPCRecord? = npc.Record
        print(npc.Combat.IsInCombat, record and record.ClassId)
    elseif object:IsA("OblivionDoor") then
        local door = object :: OblivionDoor
        print(door.Locked, door.KeyId, door.IsDisabled)
    elseif object:IsA("OblivionWeapon") then
        local weapon = object :: OblivionWeapon
        local record: TES4WeaponRecord? = weapon.Record
        print(record, weapon.IsEquipLocked)
    end
end
