local ui = OpenMW.UI
local theme = ui.Morrowind
local services = OpenMW.Services
local registry = services.ScriptSettingsService
local text = services.L10NService.GetContext('OMWEngine')
local menuText = services.L10NService.GetContext('LuaV2Title')
local size = ui.LayoutVector.new
local rowHeight = theme.ListItem.GetHeight()
local flow = require('scripts.omw-v2.ui.layout')
local pixels, fraction = ui.GridTrack.Pixels, ui.GridTrack.Fraction

local function new(parent)
    local root = ui.Frame.new()
    root.Name = 'ScriptsPage'
    root.Size = size(1, 0, 1, 0)
    root.Parent = parent

    local columns = flow.Grid(root, {fraction(.37), fraction(.63)}, {fraction(1)})
    local main = flow.Grid(columns, {fraction(1)},
        {pixels(20), pixels(4), pixels(24), pixels(4), fraction(1)}, ui.Insets.new(8, 4, 8, 8))
    main.GridColumn = 1
    local searchLabel = theme.Label.new(main, menuText('SearchScriptSettings'))
    searchLabel.GridRow = 1
    local search = ui.TextBox.new()
    search.Name = 'ScriptPageSearch'
    search.GridRow = 3
    search.Parent = main

    local list = theme.Box.new()
    list.Name = 'ScriptPageList'
    list.GridRow = 5
    list.Parent = main
    local view = theme.ScrollPanel.new({WheelStep = rowHeight * 3})
    local listBody = flow.Grid(list, {fraction(1)}, {fraction(1)}, ui.Insets.new(3, 3, 3, 3))
    view.Root.Parent = listBody
    local rows = flow.Grid(view.Content, {fraction(1)}, {})

    local side = ui.Frame.new()
    side.Parent = columns
    local panelLayout = flow.Grid(side, {fraction(1)}, {fraction(1)}, ui.Insets.new(0, 8, 8, 8))
    side.GridColumn = 2
    local panel = theme.Box.new()
    panel.Parent = panelLayout
    local page = flow.Grid(panel, {fraction(1)}, {fraction(1)}, ui.Insets.new(4, 4, 4, 4))
    local host = ui.ScriptSettingsPage.new()
    host.Name = 'ScriptPageContent'
    host.Parent = page
    local emptyResults = flow.Grid(side, {fraction(1)}, {pixels(22)}, ui.Insets.new(8, 12, 8, 0))
    local disabled = flow.Grid(root, {fraction(1)}, {pixels(22)}, ui.Insets.new(8, 8, 8, 0))
    local status = theme.Label.new(disabled, '', nil, nil, 'ScriptPageStatus')

    local selected, revision
    local buttons = {}
    local pageButtons = {}
    local visited = false
    local searchFocused = false
    search.SelectionGained:Connect(function() searchFocused = true end)
    search.SelectionLost:Connect(function() searchFocused = false end)

    local function select(id)
        selected = id
        host.PageId = id
        visited = visited or id ~= nil
        for _, row in buttons do row.Button.SetSelected(row.Id == id) end
    end

    local function createPageButton(page)
        local item = theme.ListItem.new()
        item.Root.Size = size(1, 0, 0, rowHeight)
        item.Root.Parent = rows
        local row = {Id = page.Id, Button = item}
        item.Activated:Connect(function() select(page.Id) end)
        view.RevealOnFocus(item.Root)
        pageButtons[page.Id] = row
        return row
    end

    local function refresh(query)
        local pages = registry:GetPages()
        local currentRevision = registry:GetRevision()
        local words = {}
        for word in query:lower():gmatch('%S+') do table.insert(words, word) end
        local matches = {}
        for _, page in pages do
            local name, hints = page.Name:lower(), page.SearchHints:lower()
            local score = 0
            for _, word in words do
                if name:find(word, 1, true) then score += 2
                elseif hints:find(word, 1, true) then score += 1
                else score = -1 break end
            end
            if score >= 0 then table.insert(matches, {Page = page, Score = score}) end
        end
        table.sort(matches, function(a, b)
            if a.Score ~= b.Score then return a.Score > b.Score end
            if a.Page.Name ~= b.Page.Name then return a.Page.Name < b.Page.Name end
            return a.Page.Id < b.Page.Id
        end)

        for _, row in buttons do row.Button.Root.Visible = false end
        table.clear(buttons)
        local restoreFocus = false
        if currentRevision ~= revision then
            local present = {}
            for _, page in pages do present[page.Id] = true end
            for id, row in pageButtons do
                if not present[id] then
                    row.Button.Root:Destroy()
                    pageButtons[id] = nil
                    restoreFocus = searchFocused
                end
            end
        end
        local keepSelection = false
        for i, match in matches do
            local page = match.Page
            keepSelection = keepSelection or page.Id == selected
            local row = pageButtons[page.Id] or createPageButton(page)
            local item = row.Button
            item.Root.Name = page.Name
            item.Root.GridRow = i
            item.Label.Text = page.Name
            item.Root.Visible = true
            buttons[i] = row
        end
        view.Content.Size = size(1, 0, 0, #buttons * rowHeight)
        view.SetPosition(0, 0)
        local available = #pages > 0
        search.Visible, searchLabel.Visible, list.Visible, panel.Visible = available, available, available, available
        status.Visible = not available or #buttons == 0
        status.Text = if available then menuText('NoScriptPagesFound') else text('ScriptsDisabled')
        status.Parent = if available then emptyResults else disabled
        select(if keepSelection then selected else buttons[1] and buttons[1].Id)
        revision = currentRevision
        if restoreFocus and available then search:Focus() end
    end

    search.TextChanged:Connect(refresh)
    services.RunService.PreRender:Connect(function()
        if not root.Visible then return end
        if revision ~= registry:GetRevision() then refresh(search.Text) end
    end, root)

    return {
        Root = root,
        Focus = function()
            refresh(search.Text)
            if search.Visible then search:Focus() end
        end,
        Save = function()
            if visited then registry:Save() end
            visited = false
        end,
    }
end

return table.freeze({new = new})
