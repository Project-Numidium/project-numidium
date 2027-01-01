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
    --- Compatibility alias for Numidium.MorrowindServices.MWScriptService.
    MWScriptService: MWScriptService?,
    --- Compatibility alias for Numidium.OblivionServices.OBScriptService.
    OBScriptService: OBScriptService?,
    TimeService: TimeService?,
    --- Compatibility alias for Numidium.MorrowindServices.WeatherService.
    WeatherService: WeatherService?,
    --- Compatibility alias for Numidium.MorrowindServices.CombatService.
    CombatService: CombatService?,
    --- Compatibility alias for Numidium.MorrowindServices.CommandService.
    CommandService: CommandService?,
    AnimationService: AnimationService?,
    SimulationService: SimulationService?,
    ReferenceService: ReferenceService?,
    NavigationService: NavigationService?,
    ContactService: ContactService?,
    ActorMovementService: ActorMovementService?,
    --- Compatibility alias for Numidium.MorrowindServices.InteractionService.
    InteractionService: InteractionService?,
    EquipmentService: EquipmentService?,
    ItemService: ItemService?,
    InventoryService: InventoryService?,
    --- Compatibility alias for Numidium.MorrowindServices.InteractionViewService.
    InteractionViewService: InteractionViewService?,
    --- Compatibility alias for Numidium.MorrowindServices.MapService.
    MapService: MapService?,
    --- Compatibility alias for Numidium.MorrowindServices.InventoryViewService.
    InventoryViewService: InventoryViewService?,
    --- Compatibility alias for Numidium.MorrowindServices.CharacterService.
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
