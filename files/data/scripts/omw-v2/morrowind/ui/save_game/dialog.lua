local UI = OpenMW.UI
local MorrowindUI = UI.Morrowind
local Services = OpenMW.Services
local SaveService = Services.SaveService
local LocalizeEngine = Services.L10NService.GetContext('OMWEngine')
local LocalizeInterface = Services.L10NService.GetContext('Interface')
local LocalizeMenu = Services.L10NService.GetContext('LuaV2Title')
local LayoutVector = UI.LayoutVector
local Enum = OpenMW.Enum
local Signal = require('scripts.omw-v2.signal')
local SaveList = require('scripts.omw-v2.morrowind.ui.save_games.list')
local SavePreview = require('scripts.omw-v2.morrowind.ui.save_games.preview')
local Confirmation = require('scripts.omw-v2.morrowind.ui.components.confirmation')
local DialogControls = require('scripts.omw-v2.morrowind.ui.save_games.controls')

local SaveDialog = {}
SaveDialog.__index = SaveDialog

function SaveDialog.new()
    local self = setmetatable({}, SaveDialog)
    self.Closed = Signal.new()
    self.Saved = Signal.new()

    self.Window = MorrowindUI.TitledWindow.new(LocalizeMenu('SaveGame'), {
        InitialWidth = 680, InitialHeight = 470, MinimumWidth = 500, MinimumHeight = 365, ViewportMargin = 12,
    })

    self.Root = self.Window.Root
    self.Root.Name = 'SaveGameDialog'
    self.Root.ZIndex = 4

    local content = self.Root:FindFirstDescendantByName('InnerContent')
    local header, body, footer = DialogControls.CreateLayout(content)

    self.Preview = SavePreview.new()
    self.Preview.Root.GridColumn = 2
    self.Preview.Root.Parent = body

    self.Modal = Confirmation.new(self.Window.Root, content, self.Window.CancelDrag)

    local newSave = DialogControls.CreateButton(header, 'NewSave', LocalizeMenu('NewSave'), 124)
    newSave.Root.GridJustifySelf = Enum.Alignment.Start

    local caption = MorrowindUI.Label.new()
    caption.Name = 'SaveNameLabel'
    caption.Text = LocalizeMenu('SaveName')
    caption.Size = LayoutVector.new(0, 0, 0, 24)
    caption.Parent = footer
    caption.FitWidthToContent = true
    caption.TextAlignV = Enum.Alignment.Center

    self.SaveName = UI.TextBox.new()
    self.SaveName.Name = 'SaveName'
    self.SaveName.Size = LayoutVector.new(0, 0, 0, 24)
    self.SaveName.FlexGrow = 1
    self.SaveName.Parent = footer

    self.Submit = DialogControls.CreateButton(footer, 'SubmitSave', LocalizeMenu('Save'))
    self.Cancel = DialogControls.CreateButton(footer, 'CancelSave', LocalizeInterface('Cancel'))

    self.List = SaveList.new()
    self.IsSaving, self.IsClosed = false, false
    self.List.Root.Parent = body

    self.List.Accepted:Connect(function() self:SubmitSave() end)
    self.List.SelectionChanged:Connect(function(slot) self:OnSelectionChanged(slot) end)

    newSave.Activated:Connect(function()
        self.List.Select(nil)
        self:StartNewSave()
    end)
    self.Cancel.Activated:Connect(function() return self:Close() end)
    self.Submit.Activated:Connect(function() self:SubmitSave() end)
    self.SaveName.KeyDown:Connect(function(event)
        if event.ScanCodeName == 'Return' or event.ScanCodeName == 'Keypad Enter' then
            self:SubmitSave()
        end
    end)

    return table.freeze({
        Root = self.Root,
        Closed = self.Closed.Event,
        Saved = self.Saved.Event,
        Open = function() self:Open() end,
        Close = function() return self:Close() end,
        Back = function() self:Back() end,
    })
end

function SaveDialog:OnSelectionChanged(slot)
    self.Preview:ShowSlot(slot, slot and slot.Metadata.PlayerName)

    if slot then
        self.SaveName.Text = slot.Description
        self.Submit.Label.Text = LocalizeMenu('OverwriteSave')
    else
        self.SaveName.Text = ''
        self.Submit.Label.Text = LocalizeMenu('Save')
    end
end

function SaveDialog:StartNewSave()
    local suggestedName = SaveService:GetSuggestedName()
    self.SaveName.Text = suggestedName or ''

    if suggestedName then
        self.Submit.Root:Focus()
    else
        self.SaveName:Focus()
    end
end

function SaveDialog:Back()
    if not self.IsSaving and not self.Modal:Close() then
        self:Close()
    end
end

function SaveDialog:Close()
    if self.IsClosed or self.IsSaving then
        return
    end

    self.IsClosed = true
    if self.InputCapture then
        self.InputCapture:Release()
        self.InputCapture = nil
    end

    self.Root:Destroy()
    self.Closed:Fire()
end

function SaveDialog:RefreshSaves()
    local network = Services.NetworkService

    if network and SaveService:CanSnapshot() then
        self.List.SetSlots(SaveService:GetSnapshots(network:GetWorldId(), network:GetCharacterId()))
        return
    end

    local character = SaveService:GetCurrentCharacter()
    self.List.SetSlots(
        if character then
            SaveService:GetSaves(character)
        else
            {}
    )
end

function SaveDialog:ShowError(reason)
    local context = if reason == 'EmptySaveNameError' or reason == 'SaveGameDenied' then LocalizeEngine else LocalizeMenu

    self.Modal:Open(context(reason), nil, self.SaveName)
end

function SaveDialog:OnSaveCompleted(result, description)
    self.IsSaving = false

    if result == 'Saved' then
        self:Close()
        self.Saved:Fire()
        return
    end

    self.Root.Visible = true

    if result == 'SaveNotFound' then
        self:RefreshSaves()
        self.SaveName.Text = description
    end

    self:ShowError(result)
end

function SaveDialog:RequestSave(slot, description)
    local operation, reason

    if Services.NetworkService and SaveService:CanSnapshot() then
        operation, reason = SaveService:SaveSnapshot(description, 'Manual', if slot then slot.Id else nil)
    elseif slot then
        operation, reason = SaveService:OverwriteSave(slot.Handle, description)
    else
        operation, reason = SaveService:CreateSave(description)
    end

    if not operation then
        if reason == 'SaveNotFound' then
            self:RefreshSaves()
            self.SaveName.Text = description
        end

        self:ShowError(reason)

        return
    end

    self.IsSaving = true
    self.Window.CancelDrag()
    self.Root.Visible = false

    operation.Completed:Connect(function(result)
        self:OnSaveCompleted(result, description)
    end, self.Root)
end

function SaveDialog:SubmitSave()
    if self.IsSaving or self.Modal:IsOpen() then
        return
    end

    local description = self.SaveName.Text

    if not description:find('%S') then
        self:ShowError('EmptySaveNameError')
        return
    end

    local slot = self.List.GetSelected()

    if slot then
        self.Modal:Open(LocalizeEngine('OverwriteGameConfirmation'), function() self:RequestSave(slot, description) end, self.SaveName)
    else
        self:RequestSave(slot, description)
    end
end

function SaveDialog:Open()
    if self.InputCapture then
        return
    end

    self.Window.FitViewport()
    self:RefreshSaves()
    self.InputCapture = Services.UIService:CaptureInput(self.Root)
    self:StartNewSave()
end

return table.freeze({new = SaveDialog.new})
