local UI = Numidium.UI
local MorrowindUI = UI.Morrowind
local Services = Numidium.Services
local SaveService = Services.SaveService
local LocalizeEngine = Services.L10NService.GetContext('NumidiumEngine')
local LocalizeInterface = Services.L10NService.GetContext('Interface')
local LocalizeMenu = Services.L10NService.GetContext('LuaV2Title')
local LayoutVector = UI.LayoutVector
local Signal = require('scripts.numidium-v2.signal')
local SaveList = require('scripts.numidium-v2.morrowind.ui.save_games.list')
local SavePreview = require('scripts.numidium-v2.morrowind.ui.save_games.preview')
local Confirmation = require('scripts.numidium-v2.morrowind.ui.components.confirmation')
local DialogControls = require('scripts.numidium-v2.morrowind.ui.save_games.controls')
local Layout = require('scripts.numidium-v2.ui.layout')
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
    self.Modal = Confirmation.new(self.Window.Root, self.Content, self.Window.CancelDrag)

    self.IsClosed = false

    self.List = SaveList.new()

    self.List.Root.Parent = body

    self.List.Accepted:Connect(function() self:LoadSelected() end)
    self.List.DeleteRequested:Connect(function() self:DeleteSelected() end)
    self.List.SelectionChanged:Connect(function(slot)
        self.LoadButton.SetEnabled(slot ~= nil)
        self.DeleteButton.SetEnabled(slot ~= nil and slot.Kind ~= 'Current')

        preview:ShowSlot(slot, self.Character and self.Character.PlayerName)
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
        OpenWorldPicker = function() self:OpenWorldPicker() end,
    })
end

function LoadDialog:Back()
    if self.Modal:Close() or self.Dropdown.Close(true) then
        return
    end

    self:Close()
end

function LoadDialog:OpenWorldPicker()
    if not self.Modal:IsOpen() then
        self.WorldPicker.Open()
    end
end

function LoadDialog:Close(restoreFocus)
    if self.IsClosed then
        return
    end

    self.IsClosed = true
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

    self.Modal:Open(LocalizeEngine('DeleteGameConfirmation'), function()
        self:DeleteSlot(slot, index)
    end, self.List.GetSelectedWidget())
end

function LoadDialog:DeleteSlot(slot, index)
    local success, reason = SaveService:DeleteSnapshot(slot.WorldId, slot.CharacterId, slot.Id)

    self:RefreshSlots(index)

    if not success then
        self.Modal:Open(LocalizeMenu(reason), nil, self.Cancel.Root)
    end
end

function LoadDialog:RequestLoad(slot)
    local success, reason = SaveService:PlayWorld(slot.WorldId, slot.CharacterId, slot.Id)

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

    self:RequestLoad(slot)
end

function LoadDialog:RefreshSlots(initialSlot)
    local character = self.Character
    local slots = {}

    if character then
        slots = SaveService:GetSnapshots(self.World.Id, character.Id)
        local current = character.Current
        current.Description = LocalizeMenu('CurrentProgress')
        table.insert(slots, 1, current)
    end

    self.List.SetSlots(slots, math.min(initialSlot or 1, #slots))

    if #slots == 0 then
        self.Cancel.Root:Focus()
    end
end

function LoadDialog:SelectWorld(world)
    self.Character = if world then SaveService:GetWorldCharacters(world.Id)[1] else nil
    self.World = world
    self:RefreshSlots()
end

function LoadDialog:BuildWorldPicker()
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

    local choices = {}
    local selected = self.Worlds[1]

    for index, world in self.Worlds do
        local label = world.Name

        if world.LastPlayedText then
            label ..= '   ' .. world.LastPlayedText
        end

        table.insert(choices, {Name = 'World' .. index, Value = index, Label = label})

        if world.Id == Network:GetWorldId() then
            selected = world
        end
    end

    self.WorldPicker = self.Dropdown.Add({
        Name = 'WorldPicker', Parent = self.PickerRow, Choices = choices, Size = LayoutVector.new(1, 0, 0, 24),
        Select = function(index)
            self.WorldPicker.SetValue(index)
            self:SelectWorld(self.Worlds[index])
        end,
    })

    self.WorldPicker.SetValue(if selected then table.find(self.Worlds, selected) else nil, LocalizeMenu('World'))
    self:SelectWorld(selected)
end

function LoadDialog:Open()
    if self.InputCapture then
        return
    end

    self.Worlds = SaveService:GetWorlds()

    self.Window.FitViewport()
    self:BuildWorldPicker()
    self.InputCapture = Services.UIService:CaptureInput(self.Root)
end

return table.freeze({new = LoadDialog.new})
