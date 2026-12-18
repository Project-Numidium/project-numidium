local UI = OpenMW.UI
local MorrowindUI = UI.Morrowind
local Services = OpenMW.Services
local SaveService = Services.SaveService
local MenuService = Services.MenuService
local LocalizeEngine = Services.L10NService.GetContext('OMWEngine')
local LocalizeInterface = Services.L10NService.GetContext('Interface')
local LocalizeMenu = Services.L10NService.GetContext('LuaV2Title')
local LayoutVector = UI.LayoutVector
local Signal = require('scripts.omw-v2.signal')
local SaveList = require('scripts.omw-v2.morrowind.ui.save_games.list')
local SavePreview = require('scripts.omw-v2.morrowind.ui.save_games.preview')
local Confirmation = require('scripts.omw-v2.morrowind.ui.components.confirmation')
local DialogControls = require('scripts.omw-v2.morrowind.ui.save_games.controls')

local NameDialog = require('scripts.omw-v2.morrowind.ui.multiplayer.dialogs')
local Layout = require('scripts.omw-v2.ui.layout')
local Network = Services.NetworkService
local LoadDialog = {}
LoadDialog.__index = LoadDialog

function LoadDialog.new()
    local self = setmetatable({}, LoadDialog)
    self.Closed = Signal.new()

    self.Window = MorrowindUI.TitledWindow.new(LocalizeMenu('LoadGame'), {
        InitialWidth = 680, InitialHeight = 470, MinimumWidth = 500, MinimumHeight = 365, ViewportMargin = 12,
    })

    self.Root = self.Window.Root
    self.Root.Name = 'LoadGameDialog'
    self.Root.ZIndex = 4

    self.Content = self.Root:FindFirstDescendantByName('InnerContent')

    local header, body, footer = DialogControls.CreateLayout(self.Content, if Network then 54 else 24)
    self.Header = header
    self.Names = NameDialog.new(self.Root)

    if Network then
        self.NewCharacter = DialogControls.CreateButton(footer, 'NewCharacter', LocalizeMenu('MPNewCharacter'))
        self.NewCharacter.Activated:Connect(function() self:NewProfile() end)
    end

    local preview = SavePreview.new()
    preview.Root.GridColumn = 2
    preview.Root.Parent = body

    self.DeleteButton = DialogControls.CreateButton(footer, 'DeleteSave', LocalizeEngine('DeleteGame'), 124)

    local space = UI.Frame.new()
    space.Size = LayoutVector.new(0, 0, 0, 0)
    space.FlexGrow = 1
    space.Parent = footer

    self.LoadButton = DialogControls.CreateButton(footer, 'ConfirmLoad', LocalizeInterface('OK'), 56)
    self.Cancel = DialogControls.CreateButton(footer, 'CancelLoad', LocalizeInterface('Cancel'), 74)
    self.Modal = Confirmation.new(self.Window.Root, self.Content, self.Window.CancelDrag)

    if Network then
        self:CreateRestorePrompt()
    end

    self.IsClosed = false

    self.List = SaveList.new()

    self.List.Root.Parent = body

    self.List.Accepted:Connect(function() self:LoadSelected() end)
    self.List.DeleteRequested:Connect(function() self:DeleteSelected() end)
    self.List.SelectionChanged:Connect(function(slot)
        self.LoadButton.SetEnabled(slot ~= nil)
        self.DeleteButton.SetEnabled(slot ~= nil and slot.Kind ~= 'Current')

        local character = self.Characters[self.CharacterIndex]
        preview:ShowSlot(slot, character and character.PlayerName)
    end)
    self.Cancel.Activated:Connect(function() self:Close() end)
    self.LoadButton.Activated:Connect(function() self:LoadSelected() end)
    self.DeleteButton.Activated:Connect(function() self:DeleteSelected() end)

    return table.freeze({
        Root = self.Root,
        Closed = self.Closed.Event,
        Open = function() self:Open() end,
        Close = function(restoreFocus) return self:Close(restoreFocus) end,
        Back = function() self:Back() end,
        OpenCharacterPicker = function() self:OpenCharacterPicker() end,
    })
end

function LoadDialog:Back()
    if self:CloseRestorePrompt() or self.Names:Back() or self.Modal:Close() or self.Dropdown.Close(true) then
        return
    end

    self:Close()
end

function LoadDialog:OpenCharacterPicker()
    if not self.RestoreSlot and not self.Names.Modal and not self.Modal:IsOpen() then
        self.Picker.Open()
    end
end

function LoadDialog:Close(restoreFocus)
    if self.IsClosed then
        return
    end

    self.IsClosed = true
    self:CloseRestorePrompt()
    self.Names:Close()
    if self.InputCapture then
        self.InputCapture:Release()
        self.InputCapture = nil
    end

    self.Root:Destroy()
    self.Closed:Fire(restoreFocus ~= false)
end

function LoadDialog:DeleteSelected()
    local slot, index = self.List.GetSelected()

    if not slot or slot.Kind == 'Current' then
        return
    end

    local entry = self.Characters[self.CharacterIndex]
    local character = entry.Id or entry.Handle
    self.Modal:Open(LocalizeEngine('DeleteGameConfirmation'), function()
        self:DeleteSlot(slot, character, index)
    end, self.List.GetSelectedWidget())
end

function LoadDialog:DeleteSlot(slot, character, index)
    local success, reason

    if slot.WorldId then
        success, reason = SaveService:DeleteSnapshot(slot.WorldId, slot.CharacterId, slot.Id)
    else
        success, reason = SaveService:Delete(slot.Handle)
    end

    self:RefreshCharacters(character, index)

    if not success then
        self.Modal:Open(LocalizeMenu(reason), nil, self.Cancel.Root)
    end
end

function LoadDialog:CreateRestorePrompt()
    self.RestorePrompt = MorrowindUI.MessageModal.new(self.Root, {
        Width = 444, Height = 176, Background = self.Content,
    })

    local body = Layout.Column(self.RestorePrompt.Content, 6, UI.Insets.new(12, 6, 12, 8))
    local message = MorrowindUI.Label.new(body, LocalizeMenu('RestoreWorld'), LayoutVector.new(1, 0, 0, 52))

    message.TextWrapped = true
    message.TextAlignH = OpenMW.Enum.Alignment.Center
    message.TextAlignV = OpenMW.Enum.Alignment.Center

    self.UseLatest = DialogControls.CreateButton(body, 'LoadLatestCharacter', LocalizeMenu('LoadLatestCharacter'), 0)
    self.UseLatest.Activated:Connect(function() self:ChooseCharacterVersion(false) end)

    local historical = DialogControls.CreateButton(body, 'LoadSavedCharacter', LocalizeMenu('LoadSavedCharacter'), 0)
    historical.Activated:Connect(function() self:ChooseCharacterVersion(true) end)

    local cancel = DialogControls.CreateButton(body, 'CancelRestore', LocalizeInterface('Cancel'), 0)
    cancel.Activated:Connect(function() self:CloseRestorePrompt() end)
end

function LoadDialog:CloseRestorePrompt()
    if not self.RestoreSlot then
        return false
    end

    self.RestoreSlot = nil
    return self.RestorePrompt.Close()
end

function LoadDialog:ChooseCharacterVersion(restoreCharacter)
    local slot = self.RestoreSlot

    if not self:CloseRestorePrompt() then
        return
    end

    if restoreCharacter then
        self.Modal:Open(LocalizeMenu('ConfirmCharacterRollback'), function()
            self:RequestLoad(slot, true)
        end, self.List.GetSelectedWidget())
    else
        self:RequestLoad(slot, false)
    end
end

function LoadDialog:RequestLoad(slot, restoreCharacter)
    local success, reason

    if slot.WorldId then
        success, reason = SaveService:PlayWorld(slot.WorldId, slot.CharacterId, slot.Id, slot.NewName, restoreCharacter)
    else
        success, reason = SaveService:Load(slot.Handle)
    end

    if success then
        self:Close(false)
    else
        self.Modal:Open(LocalizeMenu(reason), nil, self.Cancel.Root)
    end
end

function LoadDialog:LoadSelected()
    local slot = self.List.GetSelected()

    if not slot then
        return
    end

    if slot.Id and slot.WorldId then
        self.Window.CancelDrag()
        self.RestoreSlot = slot
        self.RestorePrompt.Open(self.UseLatest.Root, self.List.GetSelectedWidget())
    elseif MenuService.IsGameRunning() then
        self.Modal:Open(LocalizeEngine('LoadGameConfirmation'), function() self:RequestLoad(slot) end, self.List.GetSelectedWidget())
    else
        self:RequestLoad(slot)
    end
end

function LoadDialog:SelectCharacter(index, initialSlot)
    self.CharacterIndex = index

    local character = self.Characters[index]

    local slots = {}

    if character and Network then
        slots = SaveService:GetSnapshots(self.World.Id, character.Id)
        local current = character.Current
        current.Description = LocalizeMenu('CurrentProgress')
        table.insert(slots, 1, current)
    elseif character then
        slots = SaveService:GetSaves(character.Handle)
    end

    self.List.SetSlots(slots, math.min(initialSlot or 1, #slots))

    if #slots == 0 then
        local button = if self.World then self.NewCharacter else self.Cancel
        button.Root:Focus()
    end
end

function LoadDialog:RefreshCharacters(previous, initialSlot)
    if self.PickerHost then
        self.PickerRow:Destroy()
        self.PickerHost:Destroy()
    end

    self.PickerRow = Layout.Column(self.Header, 6)
    self.PickerHost = UI.Frame.new()
    self.PickerHost.Size = LayoutVector.new(1, 0, 1, 0)
    self.PickerHost.ZIndex = 2
    self.PickerHost.Parent = self.Content

    self.Dropdown = MorrowindUI.Dropdown.new(self.PickerHost, function(open)
        local slot = self.List.GetSelected()
        local hasSlot = slot ~= nil
        self.List.Root.Enabled, self.LoadButton.Root.Enabled, self.DeleteButton.Root.Enabled, self.Cancel.Root.Enabled
            = not open, not open and hasSlot, not open and hasSlot and slot.Kind ~= 'Current', not open
    end)

    local preferred
    if Network then
        self:BuildWorldPicker()
        self.Characters = {}

        local canCreate = false
        if self.World then
            self.Characters, canCreate = SaveService:GetWorldCharacters(self.World.Id)
        end

        self.NewCharacter.SetEnabled(canCreate)
    else
        self.Characters, preferred = SaveService:GetCharacters()
    end

    local choices = {}
    local selected = math.min(self.CharacterIndex or 1, #self.Characters)
    local wanted = previous or preferred

    for index, character in self.Characters do
        local name = character.PlayerName

        if character.Level then
            local class = if character.ClassName and character.ClassName ~= '' then ' ' .. character.ClassName else ''

            name = string.format('%s (%s %s%s)', name, LocalizeEngine('Level'), tostring(character.Level), class)
        end

        choices[index] = {Name = 'Character' .. index, Value = index, Label = name}

        if wanted and (character.Id or character.Handle) == wanted then
            selected = index
        end
    end

    self.Picker = self.Dropdown.Add({
        Name = 'CharacterPicker', Parent = self.PickerRow, Choices = choices, Size = LayoutVector.new(1, 0, 0, 24),
        Select = function(index)
            self.Picker.SetValue(index)
            self:SelectCharacter(index)
        end,
    })

    self.Picker.SetValue(selected, LocalizeEngine('SelectCharacter'))
    self:SelectCharacter(selected, initialSlot)
end

function LoadDialog:NewProfile()
    self.Names:Name('MPNewCharacter', 'NewProfileHint', 'MPName', 'MPCreatePlay', function(name)
        local slot = {WorldId = self.World.Id, NewName = name}

        if MenuService.IsGameRunning() then
            self.Modal:Open(LocalizeEngine('LoadGameConfirmation'), function() self:RequestLoad(slot) end, self.NewCharacter.Root)
        else
            self:RequestLoad(slot)
        end
    end)
end

function LoadDialog:BuildWorldPicker()
    local choices = {}
    local selected = self.World or self.Worlds[1]

    for index, world in self.Worlds do
        local label = world.Name

        if world.LastPlayedText then
            label ..= '   ' .. world.LastPlayedText
        end

        table.insert(choices, {Name = 'World' .. index, Value = index, Label = label})

        if not self.World and world.Id == Network:GetWorldId() then
            selected = world
        end
    end

    self.World = selected
    self.WorldPicker = self.Dropdown.Add({
        Name = 'WorldPicker', Parent = self.PickerRow, Choices = choices, Size = LayoutVector.new(1, 0, 0, 24),
        Select = function(index)
            self.World = self.Worlds[index]
            self.CharacterIndex = 1
            self:RefreshCharacters()
        end,
    })

    self.WorldPicker.SetValue(if selected then table.find(self.Worlds, selected) else nil, LocalizeMenu('World'))
end

function LoadDialog:Open()
    if self.InputCapture then
        return
    end

    if Network then
        self.Worlds = SaveService:GetWorlds()
    end

    self.Window.FitViewport()
    self:RefreshCharacters()
    self.InputCapture = Services.UIService:CaptureInput(self.Root)
end

return table.freeze({new = LoadDialog.new})
