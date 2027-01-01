# Luau v2 service boundaries

This inventory covers the declared service members. Scope describes the owner of the API. Availability also depends on the script role, initialization stage and registered providers. An application screen, ordinary world script and trusted world UI can each see different subsets. A game namespace is absent when its scope has no registered members. A namespace does not grant authority.

## Registration and migration

- Register role-specific primitives on the server or client that owns them. Keep control validation, collision, sampling, record decoding and bytecode execution native.
- Publish game contracts from the registered services in gameservices.hpp. Use the same read-only namespace for script entry points and the trusted UI. Never install a second instance just to expose an alias.
- Put game policy in the Luau game directory. The Morrowind actor module owns packages, spawn defaults, spatial sound and playback conventions. Oblivion OBScript handlers translate commands into shared operations and save their state in world pages.
- A missing capability must be observable without changing state. NavigationService.HasLinkedPoints checks the active placement, including links currently disabled. No TES3 placement supplies those links. The setter returns false for unsupported placements.
- Use ContactService for authoritative placement contacts. PhysicsService remains the geometry query API for a world or a particular cell. ActorMovementService moves server actors. MovementService handles player input and prediction.
- Shared navigation consumes PathNetwork with directed edges and floating point positions. TES3 conversion occurs after exterior origin adjustment. TES4 keeps placement links in the imported network. Disabled points affect the scene's routing view, never the shared authored data.
- Old flat game service names and SimulationService aliases remain available for existing add-ons. New callers should use the canonical entries below. Removing old names requires a separate compatibility decision.

## Member inventory

Shared entries are in Numidium.Services. Game columns give the namespace beneath Numidium. Optional means a provider, data or policy is required in addition to the normal role. All methods in a row share its scope unless qualified below.

| Service | Scope | Members |
| --- | --- | --- |
| ActivationService | Shared | Activated, RegisterHandler, RegisterScriptHandler, Request, Resolved, TravelStarting |
| ActorMovementService | Shared | AirborneStep, MoveRelative, TurnTowards |
| AnimationService | Optional | AnimationMarker, BlendMask, GetAnimationEvents, GetAnimationKeys, GetAnimationVelocity, GetAnimators, GetSequenceEvents, SampleAttachment, SetFacePose |
| CameraService | Optional | CurrentCamera, GetSceneYaw, LookInput, Rotate, SetActorPreview, SetSceneFocus |
| CombatService | MorrowindServices | ApplyDamage, Attack, BeginAttack, CancelAttack, Cast, ForgetSpell, GetPendingAttack, GetSelectedMagic, GetSpells, LearnSpell, ReleaseAttack, RequestAttack, RequestBeginAttack, RequestCancelAttack, RequestCast, RequestEnchantment, RequestReleaseAttack, SelectMagic, SelectedMagicChanged, ServeJail, SetDifficulty, UseEnchantment, UseSkill |
| CommandService | MorrowindServices | RegisterCommand |
| ContactService | Optional | GetActorsInTrigger, GetActorsStandingOn, GetActorsTouching |
| ContentService | Shared | GetCellName |
| CursorService | Shared | DefaultCursor, RegisterCursor |
| DisplayService | Shared | GetDisplayModes, SupportsGammaCorrection |
| FontService | Shared | DefaultFont, GetFonts, MeasureText, RegisterFont, WrapText |
| InputActionService | Shared | BeginRebind, BindingChanged, GetActionBinding, GetBindableActions, GetBinding, GetValue, IsPressed, RegisterAction, ResetBindings, SaveBindings, SetActionBinding, WasPressed |
| InteractionService | MorrowindServices | Choose, FinishSpeech, GetCurrent, GetSpeech, InteractionEnded, RegisterActivationRule, RegisterHandler |
| InteractionViewService | MorrowindServices | Choose, Enable, GetPage, GetRevision |
| InventoryService | Optional | CreateItem, EquipmentChanged, EquipmentRequested, Execute, GetItemReach, ItemConsumed, ItemTaken, ItemsAcquired, Opened, RegisterHandler, Request, Resolve, Resolved, SetItemState, TransactionCommitted, TransferItems |
| InventoryViewService | MorrowindServices | Close, Enable, GetArmorRating, GetMode, IsAllowed, IsForcedHidden, IsPinned, IsVisible, ResolveIcon, SetPinned, ToggleVisible |
| L10NService | Shared | GetAvailableLocales, GetFallbackString, GetGameString |
| LightingService | Optional | GetProfile, GetResolvedProfile, SetEnvironment, SetFoliagePatterns, SetLightOverrides, SetLightVolumes, SetMonochromeTint, SetProfile |
| LoadingService | Shared | Background, CenterPanel, Elapsed, FileName, IsLoading, Label, LoadingFinished, LoadingFrame, LoadingStarted, Progress, ProgressChanged, SkipMenu, Stage, StretchBackground, UseLoadingLayer, WaitForStartupVideo |
| MWScriptService | MorrowindServices | GetObjectLocal, RegisterCommand, RegisterFunction, SetCharacterGlobal, SetGlobalScope, SetObjectLocal, SetScriptScope |
| MapService | MorrowindServices | AddLocation, Configure, ExploreTile, GetFogOpacity, GetLocations, GetNotes, GetState, GetTile, GetWorldImage, ProjectLocal, RevealArea, SetNote |
| MenuService | Shared |  |
| ActorService | MorrowindServices | Destroy, GetActiveObjects, LookAt, PlayAnimation, PlaySound3D, PlayVoice, SetPackage, Spawn |
| CharacterService | MorrowindServices | CreateHeadPreview, GetAppearance, GetAttributes, GetBirthSigns, GetCharacterReview, GetCustomClass, GetRaces, GetSkills |
| MovementService | Shared | RegisterValidator, Request |
| MultiplayerService | Shared | CharacterId, IsPrivate, PlayerJoined, PlayerLeft, Role, Stopping, WorldId |
| NavigationService | Optional | HasLinkedPoints, SetLinkedPathPointsEnabled |
| NetworkService | Shared | CharacterRejected, CharactersReady, Connected, ConnectionFailed, CopyInviteCode, CreateCharacter, Disconnect, Disconnected, EnterWorld, GetCharacterId, GetCharacters, GetFailureCode, GetInviteCode, GetListenAddresses, GetSessionInfo, GetSinglePlayerWorlds, GetWorldId, GetWorldName, GetWorlds, Host, IsConnected, IsConnecting, IsHosting, IsValidAddress, Join, PrepareNewGame, SaveAndEnd, SelectCharacter, SetStartingCell, StartSinglePlayer, WorldPrepared |
| OBScriptService | OblivionServices | GetFunction, RegisterCommand |
| PerformanceService | Shared | GetSnapshot, SetMonitoring |
| PersistenceService | Shared | Decode, Encode, Get, RequestAutosave, Set |
| PhysicsService | Optional | Capsulecast, GetCollisionHalfExtents, OverlapsCapsule, Raycast, Spherecast |
| PlayerControlService | Shared | FocusChanged, GetFocusObject, InputStep, RequestActions, RequestMovement |
| PlayerService | Shared | CharacterDied, GetPlayers, LocalPlayer, PlayerAdded, PlayerRemoved |
| ProjectileService | Shared | Advance, ContactTime, Create, Destroy, Sample |
| RecordService | Optional | CreateRecord, GetAll, GetByEditorId, GetRecord, UpdateRecord |
| RenderService | Optional | CreateModel, EmitWaterRipple, PlayEffectAt, PresentWeather, SupportsClusteredLighting, UsesDistantTerrain, ViewportPointFromWorld, WorldPointFromViewport |
| RenderTextureService | Optional | CreateViewport |
| ReplicationService | Shared | CanInteract, CreateEvent, GetEvent, GetInstance, GetVariantId, RefreshVisibility, SetAudience, SetInstance, SetOwner, SetScope, SetVariant, SetVisibilityRule, SetVisibleTo |
| RunService | Shared | ContentLoaded, EngineReady, FinishPlayerDeath, GameStateChanged, GetGameState, Heartbeat, IsPrivate, PlayerDeathAnimationFinished, PreRender, Role, Stopping, WorldEntered, WorldLeft |
| SaveService | Shared | CanSnapshot, DeleteSnapshot, GetSnapshots, GetSuggestedName, GetWorldCharacters, GetWorldScreenshot, GetWorlds, PlayWorld, SaveSnapshot |
| ScriptSettingsService | Optional | GetPages, GetRevision, Save |
| SettingsService | Shared | Audio, Camera, Gameplay, Graphics, Input, Interface, Language, Lighting, Shadows, Terrain, Video, Water |
| ShaderService | Optional | GetEffects, GetPreferences, GetTimings, SavePreferences, SetChain, SetProfiling |
| SimulationService | Shared | GetActiveCells, GetMarkerPlacement, GetObjectsInRadius, RelocateActor, ResolvePlacement, SetCellPinned, TeleportPlayer |
| SoundService | Optional | PlaySoundAt, PlaySoundFile, PlaySoundOn, PlaySpeech, StopSpeech, UpdateSpeech |
| TimeService | Optional | Delay, GetRenderTime, GetTime, OnRestRequested, OnTimePassageRequested, PassTime, Pause, PausedStep, SetPauseWhenEmpty, SetTimeScale, TimePassed |
| UIService | Shared | CaptureInput, GetFocusedWidget, GetHistory, GetPointerPosition, GetWindowBounds, HistoryLimit, ImportWindowLayout, IsFullHelpEnabled, IsHUDVisible, IsInputCaptured, IsNativeUIActive, IsPaused, IsPointOverUI, NativeCloseBlocked, Notification, SaveHistory, SetCrosshairHighlighted, SetWindowBounds, StartupCommands, ToggleMaximized, UsePassiveOverlayLayer |
| UserInputService | Shared | CompositionChanged, FocusGained, FocusLost, GamepadAxisChanged, GamepadButtonDown, GamepadButtonUp, GamepadConnected, GamepadDisconnected, GamepadEnabled, GamepadRemapped, GamepadSensorChanged, GamepadTouchDown, GamepadTouchMove, GamepadTouchUp, GetConnectedDevices, GetLastInputDevice, GetPointerPosition, InputBegan, InputChanged, InputEnded, IsWindowFocused, KeyDown, KeyRepeated, KeyUp, LastInputDeviceChanged, PointerDown, PointerEntered, PointerLeft, PointerMove, PointerUp, PointerWheel, PreferredInput, PreferredInputChanged, ReservedKeyDown, SensorChanged, TextInput, TouchDown, TouchMove, TouchUp |
| VFSService | Shared |  |
| WeatherService | MorrowindServices | GetLocalWeather, GetProfiles, GetRegionWeather, WeatherChanged |
| WorldService | Shared | GetCell, GetCells, GetObjectById, ObjectAdded, ObjectRemoved |

## Provider differences

- AnimationService exposes sampling and AnimationMarker on the server. GetAnimators and BlendMask depend on character presentation. GetSequenceEvents and SetFacePose require replica presentation.
- InventoryService uses the active game's inventory policy. Morrowind adds crime handling. RecordService mutations require server authority and a supported record type.
- TimeService.GetTime uses the selected calendar. Pause is a private client request. PausedStep and TimePassed are server signals. Morrowind supplies its rest and time passage hooks, Delay, PassTime, GetRenderTime, SetPauseWhenEmpty and SetTimeScale. Do not assume Oblivion supplies those methods.
- Render and screen services require a compatible presenter. Availability of UI and settings methods depends on the application or world binding stage. Server-only services never appear on a client merely because its game matches.
- Check optional members before calling. A service existing in both games does not imply identical assets, record types, spell rules, package vocabulary or available rendering features.
