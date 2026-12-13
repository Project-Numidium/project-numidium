local UI = OpenMW.UI
local MorrowindUI = UI.Morrowind
local Services = OpenMW.Services
local ScriptSettingsService = Services.ScriptSettingsService
local LocalizeEngine = Services.L10NService.GetContext('OMWEngine')
local LocalizeMenu = Services.L10NService.GetContext('LuaV2Title')
local LayoutVector = UI.LayoutVector
local RowHeight = MorrowindUI.ListItem.GetHeight()
local Layout = require('scripts.omw-v2.ui.layout')
local GridTrack = UI.GridTrack

local function FindMatchingPages(Pages, Query)
    local Words = {}
    for Word in Query:lower():gmatch('%S+') do table.insert(Words, Word) end
    local Matches = {}
    for _, Page in Pages do
        local Name, Hints = Page.Name:lower(), Page.SearchHints:lower()
        local Score = 0
        for _, Word in Words do
            if Name:find(Word, 1, true) then Score += 2
            elseif Hints:find(Word, 1, true) then Score += 1
            else
                Score = -1
                break
            end
        end
        if Score >= 0 then table.insert(Matches, {Page = Page, Score = Score}) end
    end
    table.sort(Matches, function(A, B)
        if A.Score ~= B.Score then return A.Score > B.Score end
        if A.Page.Name ~= B.Page.Name then return A.Page.Name < B.Page.Name end
        return A.Page.Id < B.Page.Id
    end)
    return Matches
end

local ScriptSettings = {}
ScriptSettings.__index = ScriptSettings

function ScriptSettings.new()
    local self = setmetatable({}, ScriptSettings)
    local Root = UI.Frame.new()
    Root.Name = 'ScriptsPage'
    Root.Size = LayoutVector.new(1, 0, 1, 0)

    local Columns = Layout.Grid(Root, {GridTrack.Fraction(.37), GridTrack.Fraction(.63)}, {GridTrack.Fraction(1)})
    local Main = Layout.Grid(Columns, {GridTrack.Fraction(1)},
        {GridTrack.Pixels(20), GridTrack.Pixels(4), GridTrack.Pixels(24), GridTrack.Pixels(4), GridTrack.Fraction(1)},
            UI.Insets.new(8, 4, 8, 8))
    Main.GridColumn = 1
    self.SearchLabel = MorrowindUI.Label.new(Main, LocalizeMenu('SearchScriptSettings'))
    self.SearchLabel.GridRow = 1
    self.Search = UI.TextBox.new()
    self.Search.Name = 'ScriptPageSearch'
    self.Search.GridRow = 3
    self.Search.Parent = Main

    self.List = MorrowindUI.Box.new()
    self.List.Name = 'ScriptPageList'
    self.List.GridRow = 5
    self.List.Parent = Main
    self.View = MorrowindUI.ScrollPanel.new({WheelStep = RowHeight * 3})
    local ListBody = Layout.Cell(self.List, UI.Insets.new(3, 3, 3, 3))
    self.View.Root.Parent = ListBody
    self.Rows = Layout.Grid(self.View.Content, {GridTrack.Fraction(1)}, {})

    local Side = UI.Frame.new()
    Side.Parent = Columns
    local PanelLayout = Layout.Cell(Side, UI.Insets.new(0, 8, 8, 8))
    Side.GridColumn = 2
    self.Panel = MorrowindUI.Box.new()
    self.Panel.Parent = PanelLayout
    local Page = Layout.Cell(self.Panel, UI.Insets.new(4, 4, 4, 4))
    self.Host = UI.ScriptSettingsPage.new()
    self.Host.Name = 'ScriptPageContent'
    self.Host.Parent = Page
    self.EmptyResults = Layout.Grid(Side, {GridTrack.Fraction(1)}, {GridTrack.Pixels(22)}, UI.Insets.new(8, 12, 8, 0))
    self.DisabledMessage = Layout.Grid(Root, {GridTrack.Fraction(1)}, {GridTrack.Pixels(22)}, UI.Insets.new(8, 8, 8, 0))
    self.Status = MorrowindUI.Label.new()
    self.Status.Name = 'ScriptPageStatus'
    self.Status.Parent = self.DisabledMessage

    self.Buttons = {}
    self.PageButtons = {}
    self.VisitedPage = false
    self.SearchFocused = false
    self.Search.SelectionGained:Connect(function() self.SearchFocused = true end)
    self.Search.SelectionLost:Connect(function() self.SearchFocused = false end)

    self.Search.TextChanged:Connect(function(Query) self:RefreshPages(Query) end)
    Services.RunService.PreRender:Connect(function()
        if not Root.Visible then return end
        if self.Revision ~= ScriptSettingsService:GetRevision() then self:RefreshPages(self.Search.Text) end
    end, Root)

    return {
        Root = Root,
        Focus = function()
            self:RefreshPages(self.Search.Text)
            if self.Search.Visible then self.Search:Focus() end
        end,
        Save = function()
            if self.VisitedPage then ScriptSettingsService:Save() end
            self.VisitedPage = false
        end,
    }
end

function ScriptSettings:SelectPage(Id)
    self.Selected = Id
    self.Host.PageId = Id
    self.VisitedPage = self.VisitedPage or Id ~= nil
    for _, Row in self.Buttons do Row.Button.SetSelected(Row.Id == Id) end
end

function ScriptSettings:CreatePageButton(Page)
    local Item = MorrowindUI.ListItem.new()
    Item.Root.Size = LayoutVector.new(1, 0, 0, RowHeight)
    Item.Root.Parent = self.Rows
    local Row = {Id = Page.Id, Button = Item}
    Item.Activated:Connect(function() self:SelectPage(Page.Id) end)
    self.View.RevealOnFocus(Item.Root)
    self.PageButtons[Page.Id] = Row
    return Row
end

function ScriptSettings:RefreshPages(Query)
    local Pages = ScriptSettingsService:GetPages()
    local CurrentRevision = ScriptSettingsService:GetRevision()
    local Matches = FindMatchingPages(Pages, Query)

    for _, Row in self.Buttons do Row.Button.Root.Visible = false end
    table.clear(self.Buttons)
    local RestoreFocus = false
    if CurrentRevision ~= self.Revision then
        local Present = {}
        for _, Page in Pages do Present[Page.Id] = true end
        for Id, Row in self.PageButtons do
            if not Present[Id] then
                Row.Button.Root:Destroy()
                self.PageButtons[Id] = nil
                RestoreFocus = self.SearchFocused
            end
        end
    end
    local KeepSelection = false
    for Index, Match in Matches do
        local Page = Match.Page
        KeepSelection = KeepSelection or Page.Id == self.Selected
        local Row = self.PageButtons[Page.Id] or self:CreatePageButton(Page)
        local Item = Row.Button
        Item.Root.Name = Page.Name
        Item.Root.GridRow = Index
        Item.Label.Text = Page.Name
        Item.Root.Visible = true
        self.Buttons[Index] = Row
    end
    self.View.Content.Size = LayoutVector.new(1, 0, 0, #self.Buttons * RowHeight)
    self.View.SetPosition(0, 0)
    local Available = #Pages > 0
    self.Search.Visible, self.SearchLabel.Visible, self.List.Visible, self.Panel.Visible = Available, Available, Available, Available
    self.Status.Visible = not Available or #self.Buttons == 0
    self.Status.Text = if Available then LocalizeMenu('NoScriptPagesFound') else LocalizeEngine('ScriptsDisabled')
    self.Status.Parent = if Available then self.EmptyResults else self.DisabledMessage
    self:SelectPage(if KeepSelection then self.Selected else self.Buttons[1] and self.Buttons[1].Id)
    self.Revision = CurrentRevision
    if RestoreFocus and Available then self.Search:Focus() end
end

return table.freeze({new = ScriptSettings.new})
