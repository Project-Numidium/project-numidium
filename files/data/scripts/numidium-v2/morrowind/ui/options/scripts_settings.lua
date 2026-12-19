local UI = Numidium.UI
local MorrowindUI = UI.Morrowind
local Services = Numidium.Services
local ScriptSettingsService = Services.ScriptSettingsService
local LocalizeEngine = Services.L10NService.GetContext('NumidiumEngine')
local LocalizeMenu = Services.L10NService.GetContext('LuaV2Title')
local LayoutVector = UI.LayoutVector
local rowHeight = MorrowindUI.ListItem.GetHeight()
local Layout = require('scripts.numidium-v2.ui.layout')
local GridTrack = UI.GridTrack

local function FindMatchingPages(pages, query)
    local words = {}

    for word in query:lower():gmatch('%S+') do
        table.insert(words, word)
    end

    local matches = {}

    for _, page in pages do
        local name, hints = page.Name:lower(), page.SearchHints:lower()
        local score = 0

        for _, word in words do
            if name:find(word, 1, true) then
                score += 2
            elseif hints:find(word, 1, true) then
                score += 1
            else
                score = -1
                break
            end
        end

        if score >= 0 then
            table.insert(matches, {Page = page, Score = score})
        end
    end

    table.sort(matches, function(a, b)
        if a.Score ~= b.Score then
            return a.Score > b.Score
        end

        if a.Page.Name ~= b.Page.Name then
            return a.Page.Name < b.Page.Name
        end

        return a.Page.Id < b.Page.Id
    end)

    return matches
end

local ScriptSettings = {}
ScriptSettings.__index = ScriptSettings

function ScriptSettings.new()
    local self = setmetatable({}, ScriptSettings)

    self.Root = UI.Frame.new()
    self.Root.Name = 'ScriptsPage'
    self.Root.Size = LayoutVector.new(1, 0, 1, 0)

    local columns = Layout.Grid(self.Root, {GridTrack.Fraction(.37), GridTrack.Fraction(.63)}, {GridTrack.Fraction(1)})

    local main = Layout.Grid(columns, {GridTrack.Fraction(1)},
        {GridTrack.Pixels(20), GridTrack.Pixels(4), GridTrack.Pixels(24), GridTrack.Pixels(4), GridTrack.Fraction(1)},
        UI.Insets.new(8, 4, 8, 8))
    main.GridColumn = 1

    self.SearchLabel = MorrowindUI.Label.new(main, LocalizeMenu('SearchScriptSettings'))
    self.SearchLabel.GridRow = 1

    self.Search = UI.TextBox.new()
    self.Search.Name = 'ScriptPageSearch'
    self.Search.GridRow = 3
    self.Search.Parent = main

    self.List = MorrowindUI.Box.new()
    self.List.Name = 'ScriptPageList'
    self.List.GridRow = 5
    self.List.Parent = main

    self.View = MorrowindUI.ScrollPanel.new({WheelStep = rowHeight * 3})

    local listBody = Layout.Cell(self.List, UI.Insets.new(3, 3, 3, 3))
    self.View.Root.Parent = listBody
    self.Rows = Layout.Grid(self.View.Content, {GridTrack.Fraction(1)}, {})

    local side = UI.Frame.new()
    side.Parent = columns

    local panelLayout = Layout.Cell(side, UI.Insets.new(0, 8, 8, 8))
    side.GridColumn = 2

    self.Panel = MorrowindUI.Box.new()
    self.Panel.Parent = panelLayout

    local page = Layout.Cell(self.Panel, UI.Insets.new(4, 4, 4, 4))

    self.Host = UI.ScriptSettingsPage.new()
    self.Host.Name = 'ScriptPageContent'
    self.Host.Parent = page

    self.EmptyResults = Layout.Grid(side, {GridTrack.Fraction(1)}, {GridTrack.Pixels(22)}, UI.Insets.new(8, 12, 8, 0))
    self.DisabledMessage = Layout.Grid(self.Root, {GridTrack.Fraction(1)}, {GridTrack.Pixels(22)}, UI.Insets.new(8, 8, 8, 0))

    self.Status = MorrowindUI.Label.new()
    self.Status.Name = 'ScriptPageStatus'
    self.Status.Parent = self.DisabledMessage

    self.Buttons = {}
    self.PageButtons = {}
    self.VisitedPage = false
    self.SearchFocused = false

    self.Search.SelectionGained:Connect(function() self.SearchFocused = true end)
    self.Search.SelectionLost:Connect(function() self.SearchFocused = false end)

    self.Search.TextChanged:Connect(function(query) self:RefreshPages(query) end)
    Services.RunService.PreRender:Connect(function() self:OnPreRender() end, self.Root)

    return {
        Root = self.Root,
        Focus = function() self:Focus() end,
        Save = function() self:Save() end,
    }
end

function ScriptSettings:OnPreRender()
    if self.Root.Visible and self.Revision ~= ScriptSettingsService:GetRevision() then
        self:RefreshPages(self.Search.Text)
    end
end

function ScriptSettings:Focus()
    self:RefreshPages(self.Search.Text)

    if self.Search.Visible then
        self.Search:Focus()
    end
end

function ScriptSettings:Save()
    if self.VisitedPage then
        ScriptSettingsService:Save()
    end

    self.VisitedPage = false
end

function ScriptSettings:SelectPage(id)
    self.Selected = id
    self.Host.PageId = id
    self.VisitedPage = self.VisitedPage or id ~= nil

    for _, row in self.Buttons do
        row.Button.SetSelected(row.Id == id)
    end
end

function ScriptSettings:CreatePageButton(page)
    local item = MorrowindUI.ListItem.new()
    item.Root.Size = LayoutVector.new(1, 0, 0, rowHeight)
    item.Root.Parent = self.Rows

    local row = {Id = page.Id, Button = item}

    item.Activated:Connect(function() self:SelectPage(page.Id) end)
    self.View.RevealOnFocus(item.Root)
    self.PageButtons[page.Id] = row

    return row
end

function ScriptSettings:RefreshPages(query)
    local pages = ScriptSettingsService:GetPages()
    local currentRevision = ScriptSettingsService:GetRevision()
    local matches = FindMatchingPages(pages, query)

    for _, row in self.Buttons do
        row.Button.Root.Visible = false
    end

    table.clear(self.Buttons)

    local restoreFocus = false

    if currentRevision ~= self.Revision then
        local present = {}

        for _, page in pages do
            present[page.Id] = true
        end

        for id, row in self.PageButtons do
            if not present[id] then
                row.Button.Root:Destroy()
                self.PageButtons[id] = nil
                restoreFocus = self.SearchFocused
            end
        end
    end

    local keepSelection = false

    for index, match in matches do
        local page = match.Page
        keepSelection = keepSelection or page.Id == self.Selected

        local row = self.PageButtons[page.Id] or self:CreatePageButton(page)
        local item = row.Button

        item.Root.Name = page.Name
        item.Root.GridRow = index
        item.Label.Text = page.Name
        item.Root.Visible = true

        self.Buttons[index] = row
    end

    self.View.Content.Size = LayoutVector.new(1, 0, 0, #self.Buttons * rowHeight)
    self.View.SetPosition(0, 0)

    local available = #pages > 0
    self.Search.Visible, self.SearchLabel.Visible, self.List.Visible, self.Panel.Visible = available, available, available, available

    self.Status.Visible = not available or #self.Buttons == 0

    if available then
        self.Status.Text = LocalizeMenu('NoScriptPagesFound')
        self.Status.Parent = self.EmptyResults
    else
        self.Status.Text = LocalizeEngine('ScriptsDisabled')
        self.Status.Parent = self.DisabledMessage
    end

    local selection = if keepSelection then self.Selected else self.Buttons[1] and self.Buttons[1].Id

    self:SelectPage(selection)
    self.Revision = currentRevision

    if restoreFocus and available then
        self.Search:Focus()
    end
end

return table.freeze({new = ScriptSettings.new})
