-- This is the UI surface. Multiplayer VMs expose only ContentService, RunService and MultiplayerService.
-- CLIENT also exposes Events.OnFrame. SERVER has no UI or presentation events.
declare OpenMW: {
    UI: UI,
    Enum: Enum,
    Colors: Colors,
    Events: Events,
    Services: Services,
}
