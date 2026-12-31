export type Services = {
    --- Application CLIENT, from RunService.EngineReady onward.
    MenuService: MenuService?,
    --- Application CLIENT from EngineReady, independent of the loaded game.
    PerformanceService: PerformanceService?,
    UIService: UIService,
    NetworkService: NetworkService?,
    --- Available in single-player and multiplayer world scripts. Absent in application menus.
    MultiplayerService: MultiplayerService?,
    --- Available only to world scripts.
    ActivationService: ActivationService?,
    PersistenceService: PersistenceService?,
    ReplicationService: ReplicationService?,
    MWScriptService: MWScriptService?,
    OBScriptService: OBScriptService?,
    TimeService: TimeService?,
    WeatherService: WeatherService?,
    CombatService: CombatService?,
    CommandService: CommandService?,
    AnimationService: AnimationService?,
    SimulationService: SimulationService?,
    InteractionService: InteractionService?,
    InventoryService: InventoryService?,
    InteractionViewService: InteractionViewService?,
    MapService: MapService?,
    InventoryViewService: InventoryViewService?,
    MorrowindCharacterService: MorrowindCharacterService?,
    RenderTextureService: RenderTextureService?,
    WorldService: WorldService?,
    RecordService: RecordService?,
    PlayerService: PlayerService?,
    RunService: RunService,
    --- Only available to application CLIENT scripts.
    LoadingService: LoadingService?,
    ContentService: ContentService,
    VFSService: VFSService,
    --- CLIENT scripts can read fallback strings before RunService.ContentLoaded.
    L10NService: L10NService?,
    FontService: FontService,
    SettingsService: SettingsService,
    SaveService: SaveService?,
    UserInputService: UserInputService,
    InputActionService: InputActionService,
    --- Bundled CLIENT input controllers.
    PlayerControlService: PlayerControlService?,
    CameraService: CameraService?,
    --- Available to admitted world clients and servers.
    MovementService: MovementService?,
    --- CLIENT and SERVER worlds with collision geometry.
    PhysicsService: PhysicsService?,
    ProjectileService: ProjectileService?,
    ScriptSettingsService: ScriptSettingsService?,
    CursorService: CursorService,
    DisplayService: DisplayService,
    RenderService: RenderService?,
    --- CLIENT. Available in an admitted world with a scene presenter.
    LightingService: LightingService?,
    ShaderService: ShaderService?,
    --- Available to application scripts after RunService.ContentLoaded.
    SoundService: SoundService?,
}
