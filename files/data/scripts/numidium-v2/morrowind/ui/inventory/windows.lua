local UI = Numidium.UI
local L10NService = Numidium.Services.L10NService
local LayoutVector = UI.LayoutVector
local GridTrack = UI.GridTrack
local Enum = Numidium.Enum
local Layout = require('scripts.numidium-v2.ui.layout')
local Controls = require('scripts.numidium-v2.morrowind.ui.inventory.controls')
local StatBar = require('scripts.numidium-v2.morrowind.ui.components.stat_bar')
local ItemList = require('scripts.numidium-v2.morrowind.ui.inventory.item_list')
local PaperDoll = require('scripts.numidium-v2.morrowind.ui.inventory.paper_doll')
local InventoryViewService = Numidium.MorrowindServices.InventoryViewService
local Translate = Numidium.Services.L10NService.GetContext('Interface')
local fill = LayoutVector.new(1, 0, 1, 0)
local filters = {'All', 'Weapons', 'Apparel', 'Magic', 'Misc'}

local Windows = {}
Windows.__index = Windows

function Windows.new(mapController, parent)
    local self = setmetatable({}, Windows)

    self.Root = UI.Frame.new()
    self.Root.Name = 'InventoryWindows'
    self.Root.Size = fill
    self.Root.Visible = false
    self.Root.Parent = parent or UI.Root

    self.Player = ItemList.new()
    self.Container = ItemList.new()
    self.Doll = PaperDoll.new()

    self.Panels = {}
    self:CreatePlayerWindow()
    self:CreateContainerWindow()
    self:AddPanel('Stats', require('scripts.numidium-v2.morrowind.ui.inventory.stats'), 406, 340)
    self:AddPanel('Magic', require('scripts.numidium-v2.morrowind.ui.inventory.magic'), 290, 178)
    self:AddPanel('Map', require('scripts.numidium-v2.morrowind.ui.inventory.map'), 212, 160, mapController)

    return self
end

local function EnableStacking(root)
    -- An overlay gives the entire window its own draw order, including text and child panels.
    root.Overlay = true
    root.PointerDown:Connect(function() root:BringToFront() end)
end

local function BindPanel(window, name)
    EnableStacking(window.Root)

    window.PinnedChanged:Connect(function(pinned)
        InventoryViewService:SetPinned(pinned, name)
    end)
end

function Windows:AddPanel(name, component, width, height, ...)
    local window = UI.Morrowind.TitledWindow.new('', {
        Pinnable = true,
        Pinned = InventoryViewService:IsPinned(name),
        MinimumWidth = width,
        MinimumHeight = height,
    })

    window.Root.Name = name
    window.Root.Parent = self.Root
    window.UseSavedBounds('Morrowind.' .. name)
    BindPanel(window, name)

    local panel = component.new(window, ...)
    panel.Window = window
    panel.Name = name
    table.insert(self.Panels, panel)
end

function Windows:HasPinnedPanel()
    if InventoryViewService:IsPinned() then
        return true
    end

    for _, panel in self.Panels do
        if InventoryViewService:IsPinned(panel.Name) then
            return true
        end
    end

    return false
end

function Windows:CyclePanel(direction)
    local targets = {}

    if self.PlayerWindow.Root.Visible then
        table.insert(targets, self.PlayerWindow.Root)
    end

    for _, panel in self.Panels do
        if panel.Window.Root.Visible then
            table.insert(targets, panel.Window.Root)
        end
    end

    if #targets == 0 then
        return
    end

    self.ActivePanel = ((self.ActivePanel or 1) - 1 + direction) % #targets + 1
    local root = targets[self.ActivePanel]

    root:BringToFront()

    if root == self.PlayerWindow.Root then
        self.Player:FocusFirst()
    else
        root.Selectable = true
        root:Focus()
    end
end

-- A service can host just the player panel without the pinned HUD or normal drag actions.
function Windows.ForService(parent, layout)
    local self = setmetatable({}, Windows)
    self.Root = parent
    self.Player = ItemList.new()
    self.Doll = PaperDoll.new()

    self:CreatePlayerWindow(layout)
    return self
end

function Windows:CreatePlayerWindow(layout)
    local window = UI.Morrowind.TitledWindow.new(Translate('Inventory'), {
        Pinnable = layout == nil,
        Pinned = not layout and InventoryViewService:IsPinned(),
        MinimumWidth = 340,
        MinimumHeight = 190,
    })
    local root = window.Root

    self.PlayerWindow = window
    root.Name = 'Inventory'
    root.Parent = self.Root

    if layout then
        EnableStacking(root)
        window.UseSavedBounds(layout)
    else
        BindPanel(window)
    end

    local body = Layout.Grid(root:FindFirstDescendantByName('InnerContent'),
        {GridTrack.Pixels(152), GridTrack.Fraction(1)}, {GridTrack.Fraction(1)}, UI.Insets.new(6, 6, 6, 6))
    body.GridColumnGap = 8
    self.Body = body

    self:CreatePortrait(body)

    local items = Layout.Grid(body, {GridTrack.Fraction(1)},
        {GridTrack.Auto(), GridTrack.Fraction(1), GridTrack.Pixels(24)})
    items.GridColumn = 2
    items.GridRowGap = 4

    Windows.AddBrowser(items, self.Player)
end

function Windows.AddBrowser(items, browser)
    local list = UI.Morrowind.Box.new(items)
    list.GridRow = 2
    browser.Root.Parent = Layout.Cell(list, UI.Insets.new(3, 3, 4, 4))

    local search = Windows.CreateSearchBar(items, browser)
    Windows.CreateFilters(items, browser, search)
end

function Windows.CreateSearchBar(parent, browser)
    local bar = UI.Frame.new()
    bar.GridRow = 3
    bar.Size = fill
    bar.Parent = parent

    local search = UI.TextBox.new()
    search.Name = 'Filter'
    search.Size = fill
    search.Parent = bar

    local placeholder = UI.Morrowind.Label.new(bar, Translate('SearchPlaceholder'), fill)
    placeholder.Name = 'SearchPlaceholder'
    placeholder.Padding = UI.Insets.new(6, 0, 6, 0)
    placeholder.TextAlignH = Enum.Alignment.Start
    placeholder.TextAlignV = Enum.Alignment.Center
    placeholder.Opacity = .7
    placeholder.ZIndex = 1

    search.SelectionGained:Connect(function() placeholder.Visible = false end)
    search.SelectionLost:Connect(function() placeholder.Visible = search.Text == '' end)
    search.TextChanged:Connect(function(text)
        browser:SelectFilter(browser.Filter, text)
    end)

    return search
end

function Windows:CreatePortrait(body)
    local portrait = Layout.Grid(body, {GridTrack.Fraction(1)}, {GridTrack.Pixels(24), GridTrack.Fraction(1)})
    portrait.GridColumn = 1
    portrait.GridRowGap = 6

    self.Weight = StatBar.new(Numidium.Colors:FromRGB(53, 69, 159))
    self.Weight.Root.Name = 'EncumbranceBar'
    self.Weight.Root.Size = fill
    self.Weight.Root.GridRow = 1
    self.Weight.Root.Parent = portrait

    local frame = UI.Morrowind.Box.new(portrait)
    frame.GridRow = 2

    local content = Layout.Grid(frame, {GridTrack.Fraction(1)}, {GridTrack.Fraction(1), GridTrack.Pixels(22)},
        UI.Insets.new(3, 3, 3, 3))

    local viewport = Layout.Cell(content)
    viewport.GridRow = 1
    self.Doll.Root.Parent = viewport

    self.Armor = Controls.CreateLabel(content, '')
    self.Armor.GridRow = 2
end

function Windows:UpdatePortraitWidth()
    local size = self.Body.AbsoluteSize
    local width = math.floor(math.min((size.Y - 24) / 2, size.X * .4))

    if size.X > 0 and size.X ~= self.BodyWidth then
        self.BodyWidth = size.X
        self.PlayerWindow.Heading.MaxWidth = math.max(24, size.X - 48)
    end

    if width > 0 and width ~= self.PortraitWidth then
        self.PortraitWidth = width
        self.Body.GridTemplateColumns = {GridTrack.Pixels(width), GridTrack.Fraction(1)}
        self.Doll.Root.MaxWidth = width - 6
    end
end

function Windows.CreateFilters(parent, browser, search)
    local row = Layout.Row(parent, 3)
    row.GridRow = 1
    row.FlexWrap = true
    row.FitHeightToContent = true

    local buttons = {}

    for _, name in filters do
        local button = Controls.CreateButton(row, Translate(name))
        button.SetSelected(name == 'All')
        button.Activated:Connect(function()
            browser:SelectFilter(name, search.Text)

            for filter, control in buttons do
                control.SetSelected(filter == name)
            end
        end)

        buttons[name] = button
    end
end

function Windows:CreateContainerWindow()
    local window = UI.Morrowind.TitledWindow.new('', {
        MinimumWidth = 255,
        MinimumHeight = 140,
    })
    local root = window.Root

    self.ContainerWindow = window
    EnableStacking(root)
    root.Name = 'Container'
    root.Visible = false
    root.Parent = self.Root
    window.UseSavedBounds('Morrowind.Container')

    local body = Layout.Grid(root:FindFirstDescendantByName('InnerContent'),
        {GridTrack.Fraction(1)}, {GridTrack.Fraction(1), GridTrack.Pixels(24)}, UI.Insets.new(6, 6, 6, 6))
    body.GridRowGap = 6

    local list = UI.Morrowind.Box.new(body)
    list.GridRow = 1
    self.Container.Root.Parent = Layout.Cell(list, UI.Insets.new(3, 3, 4, 4))

    local buttons = Layout.Row(body, 6)
    buttons.GridRow = 2
    buttons.FlexJustifyContent = Enum.Justification.End

    self.TakeAll = Controls.CreateButton(buttons, Translate('TakeAll'))
    self.Close = Controls.CreateButton(buttons, Translate('Close'))
end

function Windows:Update(actor, container, dt)
    self.PlayerWindow.UseSavedBounds(if container then 'Morrowind.InventoryContainer' else 'Morrowind.Inventory')

    local interactive = self.Root.Enabled
    local pinned = InventoryViewService:IsPinned()

    self.PlayerWindow.SetPinned(pinned)
    self.PlayerWindow.Root.Visible = container ~= nil or (InventoryViewService:IsVisible('Inventory') and (interactive or pinned))

    for _, panel in self.Panels do
        local isPinned = InventoryViewService:IsPinned(panel.Name)
        local visible = not container and InventoryViewService:IsVisible(panel.Name) and (interactive or isPinned)

        if panel.Window.Root.Visible and not visible then
            panel.Tooltip:Hide()
        end

        panel.Window.SetPinned(isPinned)
        panel.Window.Root.Visible = visible

        if visible then
            panel:Update(actor, dt)
        end
    end

    self.ContainerWindow.Root.Visible = container ~= nil

    if not self.PlayerWindow.Root.Visible then
        self.Doll:Release()
        return
    end

    self:UpdatePlayer(actor)

    if container then
        self.Container:Update(container)
    end
end

function Windows:UpdatePlayer(actor, preview)
    local inventory = actor.Inventory
    local gear = actor.Equipment

    self:UpdatePortraitWidth()
    self.Player:Update(inventory, preview)
    self.Doll:Update(gear, preview)

    local weight = (actor.Encumbrance or inventory.TotalWeight) + (if preview then preview.Weight else 0)

    if self.WeightValue ~= weight or inventory.Capacity ~= self.Capacity then
        self.WeightValue = weight
        self.Capacity = inventory.Capacity
        self.Weight:SetValue(math.ceil(weight), math.floor(self.Capacity))
    end

    if inventory ~= self.Inventory or inventory.Revision ~= self.Revision then
        self.Inventory = inventory
        self.Revision = inventory.Revision

        local held = gear:GetItem('CarriedRight')
        self.PlayerWindow.Heading.Text = if held then held.Name else L10NService:GetGameString('sSkillHandtohand', 'Hand-to-hand')

        local rating = tostring(math.floor(InventoryViewService:GetArmorRating()))
        local caption = Translate('Armor') .. ': ' .. rating

        self.ArmorRating = rating
        self.ArmorCaption = caption
        self.CaptionWidth = Numidium.Services.FontService:MeasureText(caption, {
            Font = self.Armor.Font,
            TextSize = self.Armor.TextSize,
        }).X
    end

    local available = self.Armor.AbsoluteSize.X
    local caption = if available < self.CaptionWidth then self.ArmorRating else self.ArmorCaption

    if self.Armor.Text ~= caption then
        self.Armor.Text = caption
    end
end

return table.freeze(Windows)
