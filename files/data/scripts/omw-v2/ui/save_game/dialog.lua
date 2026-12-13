local UI = OpenMW.UI
local MorrowindUI = UI.Morrowind
local Services = OpenMW.Services
local SaveService = Services.SaveService
local MenuService = Services.MenuService
local LocalizeEngine = Services.L10NService.GetContext('OMWEngine')
local LocalizeInterface = Services.L10NService.GetContext('Interface')
local LocalizeMenu = Services.L10NService.GetContext('LuaV2Title')
local LayoutVector = UI.LayoutVector
local Enum = OpenMW.Enum
local Signal = require('scripts.omw-v2.signal')
local SaveList = require('scripts.omw-v2.ui.save_games.list')
local SavePreview = require('scripts.omw-v2.ui.save_games.preview')
local DialogControls = require('scripts.omw-v2.ui.save_games.controls')

local SaveDialog = {}
SaveDialog.__index = SaveDialog

function SaveDialog.new()
    local self = setmetatable({}, SaveDialog)
    self.Closed = Signal.new()
    self.Window = MorrowindUI.TitledWindow.new(LocalizeMenu('SaveGame'), {
        InitialWidth = 680, InitialHeight = 470, MinimumWidth = 500, MinimumHeight = 365, ViewportMargin = 12,
    })
    self.Root = self.Window.Root
    self.Root.Name = 'SaveGameDialog'
    self.Root.ZIndex = 4
    local Content = self.Root:FindFirstDescendantByName('InnerContent')
    local Header, Body, Footer = DialogControls.CreateLayout(Content)

    local Preview = SavePreview.new()
    Preview.Root.GridColumn = 2
    Preview.Root.Parent = Body

    self.Modal = DialogControls.CreateConfirmation(self.Window, Content)
    local NewSave = DialogControls.CreateButton(Header, 'NewSave', LocalizeMenu('NewSave'), 124)
    NewSave.Root.GridJustifySelf = Enum.Alignment.Start

    local Caption = MorrowindUI.Label.new()
    Caption.Name = 'SaveNameLabel'
    Caption.Text = LocalizeMenu('SaveName')
    Caption.Size = LayoutVector.new(0, 0, 0, 24)
    Caption.Parent = Footer
    Caption.FitWidthToContent = true
    Caption.TextAlignV = Enum.Alignment.Center
    self.SaveName = UI.TextBox.new()
    self.SaveName.Name = 'SaveName'
    self.SaveName.Size = LayoutVector.new(0, 0, 0, 24)
    self.SaveName.FlexGrow = 1
    self.SaveName.Parent = Footer

    self.Submit = DialogControls.CreateButton(Footer, 'SubmitSave', LocalizeMenu('Save'))
    self.Cancel = DialogControls.CreateButton(Footer, 'CancelSave', LocalizeInterface('Cancel'))

    self.List = SaveList.new()
    self.IsSaving, self.IsClosed = false, false

    self.List.Root.Parent = Body
    self.List.Accepted:Connect(function() self:SubmitSave() end)
    self.List.SelectionChanged:Connect(function(Slot)
        Preview:ShowSlot(Slot, Slot and Slot.Metadata.PlayerName)
        self.SaveName.Text = if Slot then Slot.Description else ''
        self.Submit.Label.Text = if Slot then LocalizeMenu('OverwriteSave') else LocalizeMenu('Save')
    end)
    NewSave.Activated:Connect(function()
        self.List.Select(nil)
        self:StartNewSave()
    end)
    self.Cancel.Activated:Connect(function() return self:Close() end)
    self.Submit.Activated:Connect(function() self:SubmitSave() end)
    self.SaveName.KeyDown:Connect(function(Event)
        if Event.ScanCodeName == 'Return' or Event.ScanCodeName == 'Keypad Enter' then self:SubmitSave() end
    end)

    return table.freeze({
        Root = self.Root,
        Closed = self.Closed.Event,
        Open = function() self:Open() end,
        Close = function() return self:Close() end,
        Back = function()
            if not self.IsSaving and not self.Modal.Close() then self:Close() end
        end,
    })
end

function SaveDialog:StartNewSave()
    local SuggestedName = SaveService:GetSuggestedName()
    self.SaveName.Text = SuggestedName or ''
    if SuggestedName then self.Submit.Root:Focus() else self.SaveName:Focus() end
end

function SaveDialog:Close()
    if self.IsClosed or self.IsSaving then return end
    self.IsClosed = true
    MenuService.SetMenuOverlayOpen(false)
    self.Root:Destroy()
    self.Closed:Fire()
end

function SaveDialog:RefreshSaves()
    local Character = SaveService:GetCurrentCharacter()
    self.List.SetSlots(if Character then SaveService:GetSaves(Character) else {})
end

function SaveDialog:ShowError(Reason)
    local Context = if Reason == 'EmptySaveNameError' or Reason == 'SaveGameDenied' then LocalizeEngine else LocalizeMenu
    self.Modal.Open(Context(Reason), nil, self.SaveName)
end

function SaveDialog:OnSaveCompleted(Result, Description)
    self.IsSaving = false
    if Result == 'Saved' then
        self:Close()
        return
    end
    self.Root.Visible = true
    if Result == 'SaveNotFound' then
        self:RefreshSaves()
        self.SaveName.Text = Description
    end
    self:ShowError(Result)
end

function SaveDialog:RequestSave(Slot, Description)
    local Operation, Reason
    if Slot then
        Operation, Reason = SaveService:OverwriteSave(Slot.Handle, Description)
    else
        Operation, Reason = SaveService:CreateSave(Description)
    end
    if not Operation then
        if Reason == 'SaveNotFound' then
            self:RefreshSaves()
            self.SaveName.Text = Description
        end
        self:ShowError(Reason)
        return
    end
    self.IsSaving = true
    self.Window.CancelDrag()
    self.Root.Visible = false
    Operation.Completed:Connect(function(Result)
        self:OnSaveCompleted(Result, Description)
    end, self.Root)
end

function SaveDialog:SubmitSave()
    if self.IsSaving or self.Modal.IsOpen() then return end
    local Description = self.SaveName.Text
    if not Description:find('%S') then
        self:ShowError('EmptySaveNameError')
        return
    end
    local Slot = self.List.GetSelected()
    if Slot then
        self.Modal.Open(LocalizeEngine('OverwriteGameConfirmation'), function() self:RequestSave(Slot, Description) end, self.SaveName)
    else
        self:RequestSave(Slot, Description)
    end
end

function SaveDialog:Open()
    self.Window.FitViewport()
    self:RefreshSaves()
    MenuService.SetMenuOverlayOpen(true)
    self:StartNewSave()
end

return table.freeze({new = SaveDialog.new})
