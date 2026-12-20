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
local InventoryViewService = Numidium.Services.InventoryViewService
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

local function SaveBounds(name, x, y, width, height)
    local screenWidth, screenHeight = UI.GetViewportSize()

    InventoryViewService:SetWindowBounds(name, x / screenWidth, y / screenHeight, width / screenWidth, height / screenHeight)
end

local function RestoreBounds(root, name, minimumWidth, minimumHeight)
    local x, y, width, height = InventoryViewService:GetWindowBounds(name)
    local screenWidth, screenHeight = UI.GetViewportSize()

    width = math.min(screenWidth, math.max(minimumWidth, math.floor(width * screenWidth)))
    height = math.min(screenHeight, math.max(minimumHeight, math.floor(height * screenHeight)))
    x = math.clamp(math.floor(x * screenWidth), 0, screenWidth - width)
    y = math.clamp(math.floor(y * screenHeight), 0, screenHeight - height)

    root.Size = LayoutVector.new(0, width, 0, height)
    root.Position = LayoutVector.new(0, x, 0, y)
end

function Windows:RestoreLayout(hasContainer)
    local width, height = UI.GetViewportSize()
    local name = if hasContainer then 'InventoryContainer' else 'Inventory'

    if self.LayoutName == name and self.Width == width and self.Height == height then
        return
    end

    self.Width, self.Height = width, height
    self.LayoutName = name

    RestoreBounds(self.PlayerWindow.Root, name, 340, 190)

    for _, panel in self.Panels do
        RestoreBounds(panel.Window.Root, panel.Name, panel.MinimumWidth, panel.MinimumHeight)
    end

    if hasContainer then
        RestoreBounds(self.ContainerWindow.Root, 'Container', 255, 140)
    end
end

local function EnableStacking(root)
    -- An overlay gives the entire window its own draw order, including text and child panels.
    root.Overlay = true
    root.PointerDown:Connect(function() root:BringToFront() end)
end

function Windows:BindCaption(window, name)
    EnableStacking(window.Root)
    local caption = window.Root:FindFirstDescendantByName('Caption')

    caption.PointerDown:Connect(function(event)
        if event.ButtonName == 'Left' and event.Clicks == 2 then
            window.CancelDrag()
            InventoryViewService:ToggleMaximized(name or self.LayoutName)
            self.Width = nil
        end
    end)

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
        OnBoundsChanged = function(...) SaveBounds(name, ...) end,
    })

    window.Root.Name = name
    window.Root.Parent = self.Root
    self:BindCaption(window, name)

    local panel = component.new(window, ...)
    panel.Window = window
    panel.Name = name
    panel.MinimumWidth = width
    panel.MinimumHeight = height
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

function Windows:CreatePlayerWindow()
    local window = UI.Morrowind.TitledWindow.new(Translate('Inventory'), {
        Pinnable = true,
        Pinned = InventoryViewService:IsPinned(),
        MinimumWidth = 340,
        MinimumHeight = 190,
        OnBoundsChanged = function(...) SaveBounds(self.LayoutName, ...) end,
    })
    local root = window.Root

    self.PlayerWindow = window
    root.Name = 'Inventory'
    root.Parent = self.Root

    self:BindCaption(window)

    local body = Layout.Grid(root:FindFirstDescendantByName('InnerContent'),
        {GridTrack.Pixels(152), GridTrack.Fraction(1)}, {GridTrack.Fraction(1)}, UI.Insets.new(6, 6, 6, 6))
    body.GridColumnGap = 8
    self.Body = body

    self:CreatePortrait(body)

    local items = Layout.Grid(body, {GridTrack.Fraction(1)},
        {GridTrack.Auto(), GridTrack.Fraction(1), GridTrack.Pixels(24)})
    items.GridColumn = 2
    items.GridRowGap = 4

    self:CreateFilters(items)

    local list = UI.Morrowind.Box.new(items)
    list.GridRow = 2
    self.Player.Root.Parent = Layout.Cell(list, UI.Insets.new(3, 3, 3, 3))

    self:CreateSearchBar(items)
end

function Windows:CreateSearchBar(parent)
    local bar = UI.Frame.new()
    bar.GridRow = 3
    bar.Size = fill
    bar.Parent = parent

    self.Search = UI.TextBox.new()
    self.Search.Name = 'Filter'
    self.Search.Size = fill
    self.Search.Parent = bar

    local placeholder = UI.Morrowind.Label.new(bar, Translate('SearchPlaceholder'), fill)
    placeholder.Name = 'SearchPlaceholder'
    placeholder.Padding = UI.Insets.new(6, 0, 6, 0)
    placeholder.TextAlignH = Enum.Alignment.Start
    placeholder.TextAlignV = Enum.Alignment.Center
    placeholder.Opacity = .7
    placeholder.ZIndex = 1

    self.Search.SelectionGained:Connect(function() placeholder.Visible = false end)
    self.Search.SelectionLost:Connect(function() placeholder.Visible = self.Search.Text == '' end)
    self.Search.TextChanged:Connect(function(text)
        self.Player:SelectFilter(self.Player.Filter, text)
    end)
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

function Windows:CreateFilters(parent)
    local row = Layout.Row(parent, 3)
    row.GridRow = 1
    row.FlexWrap = true
    row.FitHeightToContent = true

    self.Filters = {}

    for _, name in filters do
        local button = Controls.CreateButton(row, Translate(name))
        button.SetSelected(name == 'All')
        button.Activated:Connect(function()
            self.Player:SelectFilter(name, self.Search.Text)

            for filter, control in self.Filters do
                control.SetSelected(filter == name)
            end
        end)

        self.Filters[name] = button
    end
end

function Windows:CreateContainerWindow()
    local window = UI.Morrowind.TitledWindow.new('', {
        MinimumWidth = 255,
        MinimumHeight = 140,
        OnBoundsChanged = function(...) SaveBounds('Container', ...) end,
    })
    local root = window.Root

    self.ContainerWindow = window
    EnableStacking(root)
    root.Name = 'Container'
    root.Visible = false
    root.Parent = self.Root

    local body = Layout.Grid(root:FindFirstDescendantByName('InnerContent'),
        {GridTrack.Fraction(1)}, {GridTrack.Fraction(1), GridTrack.Pixels(24)}, UI.Insets.new(6, 6, 6, 6))
    body.GridRowGap = 6

    self.Container.Root.GridRow = 1
    self.Container.Root.Parent = body

    local buttons = Layout.Row(body, 6)
    buttons.GridRow = 2
    buttons.FlexJustifyContent = Enum.Justification.End

    self.TakeAll = Controls.CreateButton(buttons, Translate('TakeAll'))
    self.Close = Controls.CreateButton(buttons, Translate('Close'))
end

function Windows:Update(actor, container, dt)
    local inventory = actor.Inventory
    local gear = actor.Equipment

    self:RestoreLayout(container ~= nil)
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

    self:UpdatePortraitWidth()
    self.Player:Update(inventory)
    self.Doll:Update(gear)

    local weight = actor.Encumbrance or inventory.TotalWeight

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

    if container then
        self.Container:Update(container)
    end
end

return table.freeze({new = Windows.new})
