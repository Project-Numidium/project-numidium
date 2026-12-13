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
local SaveList = require('scripts.omw-v2.ui.save_games.list')
local SavePreview = require('scripts.omw-v2.ui.save_games.preview')
local DialogControls = require('scripts.omw-v2.ui.save_games.controls')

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
    local Header, Body, Footer = DialogControls.CreateLayout(self.Content)
    self.Header = Header

    local Preview = SavePreview.new()
    Preview.Root.GridColumn = 2
    Preview.Root.Parent = Body

    self.DeleteButton = DialogControls.CreateButton(Footer, 'DeleteSave', LocalizeEngine('DeleteGame'), 124)
    local Space = UI.Frame.new()
    Space.Size = LayoutVector.new(0, 0, 0, 0)
    Space.FlexGrow = 1
    Space.Parent = Footer
    self.LoadButton = DialogControls.CreateButton(Footer, 'ConfirmLoad', LocalizeInterface('OK'), 56)
    self.Cancel = DialogControls.CreateButton(Footer, 'CancelLoad', LocalizeInterface('Cancel'), 74)
    self.Modal = DialogControls.CreateConfirmation(self.Window, self.Content)

    self.IsClosed = false
    self.List = SaveList.new()

    self.List.Root.Parent = Body
    self.List.Accepted:Connect(function() self:LoadSelected() end)
    self.List.DeleteRequested:Connect(function() self:DeleteSelected() end)
    self.List.SelectionChanged:Connect(function(Slot)
        self.LoadButton.SetEnabled(Slot ~= nil)
        self.DeleteButton.SetEnabled(Slot ~= nil)
        local Character = self.Characters[self.CharacterIndex]
        Preview:ShowSlot(Slot, Character and Character.PlayerName)
    end)
    self.Cancel.Activated:Connect(function() self:Close() end)
    self.LoadButton.Activated:Connect(function() self:LoadSelected() end)
    self.DeleteButton.Activated:Connect(function() self:DeleteSelected() end)

    return table.freeze({
        Root = self.Root,
        Closed = self.Closed.Event,
        Open = function() self:Open() end,
        Close = function(RestoreFocus) return self:Close(RestoreFocus) end,
        Back = function()
            if self.Modal.Close() or self.Dropdown.Close(true) then return end
            self:Close()
        end,
        OpenCharacterPicker = function()
            if not self.Modal.IsOpen() then self.Picker.Open() end
        end,
    })
end

function LoadDialog:Close(RestoreFocus)
    if self.IsClosed then return end
    self.IsClosed = true
    MenuService.SetMenuOverlayOpen(false)
    self.Root:Destroy()
    self.Closed:Fire(RestoreFocus ~= false)
end

function LoadDialog:DeleteSelected()
    local Slot, Index = self.List.GetSelected()
    if not Slot then return end
    local Character = self.Characters[self.CharacterIndex].Handle
    self.Modal.Open(LocalizeEngine('DeleteGameConfirmation'), function()
        local Success, Reason = SaveService:Delete(Slot.Handle)
        self:RefreshCharacters(Character, Index)
        if not Success then self.Modal.Open(LocalizeMenu(Reason), nil, self.Cancel.Root) end
    end, self.List.GetSelectedWidget())
end

function LoadDialog:RequestLoad(Slot)
    local Success, Reason = SaveService:Load(Slot.Handle)
    if Success then self:Close(false) else self.Modal.Open(LocalizeMenu(Reason), nil, self.Cancel.Root) end
end

function LoadDialog:LoadSelected()
    local Slot = self.List.GetSelected()
    if not Slot then return end
    if MenuService.IsGameRunning() then
        self.Modal.Open(LocalizeEngine('LoadGameConfirmation'), function() self:RequestLoad(Slot) end, self.List.GetSelectedWidget())
    else
        self:RequestLoad(Slot)
    end
end

function LoadDialog:SelectCharacter(Index, InitialSlot)
    self.CharacterIndex = Index
    local Character = self.Characters[Index]
    local Slots = if Character then SaveService:GetSaves(Character.Handle) else {}
    self.List.SetSlots(Slots, math.min(InitialSlot or 1, #Slots))
    if #Slots == 0 then self.Cancel.Root:Focus() end
end

function LoadDialog:RefreshCharacters(Previous, InitialSlot)
    if self.PickerHost then
        self.Picker.Root:Destroy()
        self.PickerHost:Destroy()
    end
    self.PickerHost = UI.Frame.new()
    self.PickerHost.Size = LayoutVector.new(1, 0, 1, 0)
    self.PickerHost.ZIndex = 2
    self.PickerHost.Parent = self.Content
    self.Dropdown = MorrowindUI.Dropdown.new(self.PickerHost, function(Open)
        local HasSlot = self.List.GetSelected() ~= nil
        self.List.Root.Enabled, self.LoadButton.Root.Enabled, self.DeleteButton.Root.Enabled, self.Cancel.Root.Enabled
            = not Open, not Open and HasSlot, not Open and HasSlot, not Open
    end)
    local Preferred
    self.Characters, Preferred = SaveService:GetCharacters()
    local Choices = {}
    local Selected = math.min(self.CharacterIndex or 1, #self.Characters)
    local Wanted = Previous or Preferred
    for Index, Character in self.Characters do
        local Name = Character.PlayerName
        if Character.Level then
            local Class = if Character.ClassName and Character.ClassName ~= '' then ' ' .. Character.ClassName else ''
            Name = string.format('%s (%s %s%s)', Name, LocalizeEngine('Level'), tostring(Character.Level), Class)
        end
        Choices[Index] = {Name = 'Character' .. Index, Value = Index, Label = Name}
        if Character.Handle == Wanted then Selected = Index end
    end
    self.Picker = self.Dropdown.Add({
        Name = 'CharacterPicker', Parent = self.Header, Choices = Choices, Size = LayoutVector.new(1, 0, 0, 24),
        Select = function(Index)
            self.Picker.SetValue(Index)
            self:SelectCharacter(Index)
        end,
    })
    self.Picker.SetValue(Selected, LocalizeEngine('SelectCharacter'))
    self:SelectCharacter(Selected, InitialSlot)
end

function LoadDialog:Open()
    self.Window.FitViewport()
    self:RefreshCharacters()
    MenuService.SetMenuOverlayOpen(true)
end

return table.freeze({new = LoadDialog.new})
