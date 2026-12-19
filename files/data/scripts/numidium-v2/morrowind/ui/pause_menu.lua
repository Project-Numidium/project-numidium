local Services = Numidium.Services
local MenuService = Services.MenuService
local SaveService = Services.SaveService
local RunService = Services.RunService
local NetworkService = Services.NetworkService
local UIService = Services.UIService
local LocalizeEngine = Services.L10NService.GetContext('NumidiumEngine')
local LocalizeMenu = Services.L10NService.GetContext('LuaV2Title')
local UI = Numidium.UI
local Layout = require('scripts.numidium-v2.ui.layout')
local Confirmation = require('scripts.numidium-v2.morrowind.ui.components.confirmation')
local Dialogs = require('scripts.numidium-v2.morrowind.ui.dialogs')
local PauseActions = require('scripts.numidium-v2.morrowind.ui.pause_actions')

local autosaveInterval = 600
local PauseMenu = {}
PauseMenu.__index = PauseMenu

function PauseMenu.new()
    local self = setmetatable({}, PauseMenu)

    self.Root = UI.Frame.new()
    self.Root.Name = 'PauseMenu'
    self.Root.Size = UI.LayoutVector.new(1, 0, 1, 0)
    self.Root.Visible = false

    self.Area = Layout.Cell(self.Root)
    self.Confirmation = Confirmation.new(self.Root, self.Area)

    return self
end

function PauseMenu:Mount()
    self.Root.Parent = UI.Root

    Services.UserInputService.KeyDown:Connect(function(event) self:OnKeyDown(event) end)
    Services.UserInputService.GamepadButtonDown:Connect(function(event) self:OnGamepadButtonDown(event) end)

    UIService.NativeCloseBlocked:Connect(function() self:Open(true) end)
    Services.PlayerControlService.InputStep:Connect(function(state)
        self.Dying = state.Dead and NetworkService and not NetworkService:GetSessionInfo()
    end)

    RunService.PlayerDeathAnimationFinished:Connect(function() self:OnDeathFinished() end)
    RunService.GameStateChanged:Connect(function()
        local state = RunService:GetGameState()

        if state == 'NoGame' or (state == 'Running' and self.DeathPending) then
            self:Close()
        end
    end)

    RunService.WorldEntered:Connect(function()
        self.AutosaveTime = 0
        if NetworkService and NetworkService:GetInviteCode() and self:Open() then
            self:OpenSession()
        end
    end)

    RunService.WorldLeft:Connect(function()
        self.Dying = false
        self:Close()
    end)
    RunService.PreRender:Connect(function(dt) self:Update(dt) end)
end

function PauseMenu:OnKeyDown(event)
    if event.ScanCodeName == 'Escape' then
        self:Toggle()
    end
end

function PauseMenu:OnGamepadButtonDown(event)
    if event.ButtonName == 'start' then
        self:Toggle()
    elseif event.ButtonName == 'b' and self.Root.Visible then
        self:Back()
    elseif event.ButtonName == 'y' and self.Dialog and self.Dialog.OpenCharacterPicker then
        self.Dialog.OpenCharacterPicker()
    end
end

function PauseMenu:Toggle()
    if self.Root.Visible then
        self:Back()
    else
        self:Open()
    end
end

function PauseMenu:Open(overNative)
    if self.Dying and RunService:GetGameState() == 'Running' then
        return false
    end

    if self.Root.Visible or RunService:GetGameState() == 'NoGame' or UIService:IsInputCaptured() then
        return false
    end

    if UIService:IsNativeUIActive() and not overNative then
        return false
    end

    self.Actions = PauseActions.new(self)
    self.Actions.Root.Parent = self.Area
    self.Area.Visible = true
    self.Root.Visible = true

    self.Capture = UIService:CaptureInput(self.Root, {
        Pause = true,
        CursorMode = Numidium.Enum.CursorMode.Free,
        OverNativeUI = overNative,
        AllowSaving = not overNative,
        InitialFocus = self.Actions.Buttons[1].Root,
    })

    return true
end

function PauseMenu:OnDeathFinished()
    if RunService:GetGameState() ~= 'Ended' then
        return
    end

    self:Close()
    self.DeathPending = true
end

function PauseMenu:ReloadAfterDeath(slot)
    -- Restore both halves of the snapshot, including the character's living state.
    local success, reason = SaveService:PlayWorld(slot.WorldId, slot.CharacterId, slot.Id, nil, true)

    if not success then
        self.Confirmation:Open(LocalizeMenu(reason or 'SaveNotFound'), nil, UIService:GetFocusedWidget())
    end
end

function PauseMenu:OfferLastSave()
    if not NetworkService or not NetworkService:IsConnected() or NetworkService:GetSessionInfo() then
        return
    end

    local world = NetworkService:GetWorldId()
    local character = NetworkService:GetCharacterId()

    if not world or not character then
        return
    end

    -- Snapshots are newest first. The pause menu stays underneath the confirmation on No or Escape.
    for _, slot in SaveService:GetSnapshots(world, character) do
        if slot.Id and slot.Description then
            local question = LocalizeEngine('AskLoadLastSave', {save = slot.Description})

            self.Confirmation:Open(question, function() self:ReloadAfterDeath(slot) end, UIService:GetFocusedWidget())
            return
        end
    end
end

function PauseMenu:Update(dt)
    if self.AutosaveTime and NetworkService and not self.Dying and not self.Root.Visible and not UIService:IsInputCaptured()
        and Services.SaveService:CanSnapshot() then
        self.AutosaveTime += dt

        if self.AutosaveTime >= autosaveInterval then
            self.AutosaveTime = 0
            Services.SaveService:SaveSnapshot(LocalizeMenu('AutoSnapshot'), 'Auto')
        end
    end

    if self.DeathPending and self:Open(true) then
        self.DeathPending = false
        self:OfferLastSave()
    end

    if self.Session then
        if self.Session.Root then
            self.Session:Update(dt)
        end

        if not self.Session.Root then
            self.Session = nil
            self:RestoreActions()
        end
    end
end

function PauseMenu:Back()
    if self.Confirmation:Close() then
        return
    end

    if self.Dialog then
        self.Dialog.Back()
    elseif self.Session then
        self.Session:Back()
    else
        self:Resume()
    end
end

function PauseMenu:Resume()
    if MenuService.IsGameRunning() then
        self:Close()
    end
end

function PauseMenu:Close()
    self.DeathPending = false

    if not self.Root.Visible then
        return
    end

    self.Root.Visible = false
    self.Confirmation:Close()

    if self.Dialog then
        self.Dialog.Close(false)
    end

    if self.Session and self.Session.Root then
        self.Session:Close()
    end

    self.Capture:Release()
    self.Actions.Root:Destroy()

    self.Actions = nil
    self.ReturnFocus = nil
    self.Session = nil
    self.Dialog = nil
end

function PauseMenu:HideActions()
    self.ReturnFocus = UIService:GetFocusedWidget() or self.Actions.Buttons[1].Root
    self.Area.Visible = false
end

function PauseMenu:RestoreActions()
    if self.Root.Visible then
        self.Area.Visible = true
        self.ReturnFocus:Focus()
        self.ReturnFocus = nil
    end
end

function PauseMenu:AttachDialog(dialog)
    dialog.Root.Parent = self.Root
    dialog.Closed:Connect(function()
        self.Dialog = nil
        self:RestoreActions()
    end)

    return dialog
end

function PauseMenu:OpenDialog(dialog)
    self:HideActions()
    self.Dialog = dialog
    dialog.Open()
end

function PauseMenu:OpenOptions()
    if not self.Options then
        self.Options = self:AttachDialog(Dialogs.CreateOptions())
    end

    self:OpenDialog(self.Options)
end

function PauseMenu:OpenSave()
    local dialog = self:AttachDialog(Dialogs.CreateSaveDialog())
    dialog.Saved:Connect(function() self:Resume() end)
    self:OpenDialog(dialog)
end

function PauseMenu:OpenLoad()
    self:OpenDialog(self:AttachDialog(Dialogs.CreateLoadDialog()))
end

function PauseMenu:OpenSession(confirmLeave, quit)
    self:HideActions()
    self.Session = Dialogs.CreateSession(self.Root, function() self:Resume() end)
    self.Session:Open(confirmLeave, quit)
end

function PauseMenu:ReturnToTitle()
    if self.Actions.Multiplayer then
        self:OpenSession(true, false)
    else
        MenuService.ReturnToTitle()
    end
end

function PauseMenu:ConfirmNewGame()
    self.Confirmation:Open(LocalizeEngine('NewGameConfirmation'), MenuService.NewGame, UIService:GetFocusedWidget())
end

function PauseMenu:ConfirmQuit()
    if self.Actions.Multiplayer then
        self:OpenSession(true, true)
    else
        self.Confirmation:Open(LocalizeEngine('QuitGameConfirmation'), MenuService.Quit, UIService:GetFocusedWidget())
    end
end

return table.freeze(PauseMenu)
