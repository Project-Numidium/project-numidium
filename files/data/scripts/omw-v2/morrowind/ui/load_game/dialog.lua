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
local SaveConfirmation = require('scripts.omw-v2.morrowind.ui.save_games.confirmation')
local DialogControls = require('scripts.omw-v2.morrowind.ui.save_games.controls')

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

    local header, body, footer = DialogControls.CreateLayout(self.Content)
    self.Header = header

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
    self.Modal = SaveConfirmation.new(self.Window, self.Content)

    self.IsClosed = false

    self.List = SaveList.new()

    self.List.Root.Parent = body

    self.List.Accepted:Connect(function() self:LoadSelected() end)
    self.List.DeleteRequested:Connect(function() self:DeleteSelected() end)
    self.List.SelectionChanged:Connect(function(slot)
        self.LoadButton.SetEnabled(slot ~= nil)
        self.DeleteButton.SetEnabled(slot ~= nil)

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
    if self.Modal:Close() or self.Dropdown.Close(true) then
        return
    end

    self:Close()
end

function LoadDialog:OpenCharacterPicker()
    if not self.Modal:IsOpen() then
        self.Picker.Open()
    end
end

function LoadDialog:Close(restoreFocus)
    if self.IsClosed then
        return
    end

    self.IsClosed = true
    MenuService.SetMenuOverlayOpen(false)
    self.Root:Destroy()
    self.Closed:Fire(restoreFocus ~= false)
end

function LoadDialog:DeleteSelected()
    local slot, index = self.List.GetSelected()

    if not slot then
        return
    end

    local character = self.Characters[self.CharacterIndex].Handle
    self.Modal:Open(LocalizeEngine('DeleteGameConfirmation'), function()
        self:DeleteSlot(slot, character, index)
    end, self.List.GetSelectedWidget())
end

function LoadDialog:DeleteSlot(slot, character, index)
    local success, reason = SaveService:Delete(slot.Handle)
    self:RefreshCharacters(character, index)

    if not success then
        self.Modal:Open(LocalizeMenu(reason), nil, self.Cancel.Root)
    end
end

function LoadDialog:RequestLoad(slot)
    local success, reason = SaveService:Load(slot.Handle)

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

    if MenuService.IsGameRunning() then
        self.Modal:Open(LocalizeEngine('LoadGameConfirmation'), function() self:RequestLoad(slot) end, self.List.GetSelectedWidget())
    else
        self:RequestLoad(slot)
    end
end

function LoadDialog:SelectCharacter(index, initialSlot)
    self.CharacterIndex = index

    local character = self.Characters[index]

    local slots = if character then SaveService:GetSaves(character.Handle) else {}

    self.List.SetSlots(slots, math.min(initialSlot or 1, #slots))

    if #slots == 0 then
        self.Cancel.Root:Focus()
    end
end

function LoadDialog:RefreshCharacters(previous, initialSlot)
    if self.PickerHost then
        self.Picker.Root:Destroy()
        self.PickerHost:Destroy()
    end

    self.PickerHost = UI.Frame.new()
    self.PickerHost.Size = LayoutVector.new(1, 0, 1, 0)
    self.PickerHost.ZIndex = 2
    self.PickerHost.Parent = self.Content

    self.Dropdown = MorrowindUI.Dropdown.new(self.PickerHost, function(open)
        local hasSlot = self.List.GetSelected() ~= nil
        self.List.Root.Enabled, self.LoadButton.Root.Enabled, self.DeleteButton.Root.Enabled, self.Cancel.Root.Enabled
            = not open, not open and hasSlot, not open and hasSlot, not open
    end)

    local preferred
    self.Characters, preferred = SaveService:GetCharacters()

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

        if character.Handle == wanted then
            selected = index
        end
    end

    self.Picker = self.Dropdown.Add({
        Name = 'CharacterPicker', Parent = self.Header, Choices = choices, Size = LayoutVector.new(1, 0, 0, 24),
        Select = function(index)
            self.Picker.SetValue(index)
            self:SelectCharacter(index)
        end,
    })

    self.Picker.SetValue(selected, LocalizeEngine('SelectCharacter'))
    self:SelectCharacter(selected, initialSlot)
end

function LoadDialog:Open()
    self.Window.FitViewport()
    self:RefreshCharacters()
    MenuService.SetMenuOverlayOpen(true)
end

return table.freeze({new = LoadDialog.new})
