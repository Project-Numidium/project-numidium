local UI = Numidium.UI
local Services = Numidium.Services
local Enum = Numidium.Enum
local LayoutVector = UI.LayoutVector
local GridTrack = UI.GridTrack
local Layout = require('scripts.numidium-v2.ui.layout')
local Windows = require('scripts.numidium-v2.morrowind.ui.inventory.windows')
local Controls = require('scripts.numidium-v2.morrowind.ui.inventory.controls')
local Stock = require('scripts.numidium-v2.morrowind.barter_stock')
local ItemList = require('scripts.numidium-v2.morrowind.ui.inventory.item_list')
local ItemSounds = require('scripts.numidium-v2.morrowind.item_sounds')
local Quantity = require('scripts.numidium-v2.morrowind.ui.inventory.quantity')
local TooltipView = require('scripts.numidium-v2.morrowind.ui.tooltips.view')
local MessageStack = require('scripts.numidium-v2.morrowind.ui.message_stack')
local fill = LayoutVector.new(1, 0, 1, 0)
local maxGold = 2147483647

local Barter = {}
Barter.__index = Barter

local function Caption(key, fallback)
    return Services.L10NService:GetGameString(key, fallback)
end

local function NewPreview()
    return {Items = {}, Counts = {}, Pending = {}, Weight = 0, HiddenSlots = {}}
end

local function AddStack(preview, item, count, pending)
    if count > 0 then
        table.insert(preview.Items, item)
        preview.Counts[item] = count
        preview.Pending[item] = pending
    end
end

function Barter.new(target, submit)
    local self = setmetatable({}, Barter)
    self.Target = target
    self.Submit = submit
    self.Actor = Services.PlayerService.LocalPlayer.Actor
    self.Balance = 0
    self.Quote = 0

    self.Root = UI.Frame.new()
    self.Root.Name = 'BarterMode'
    self.Root.Overlay = true
    self.Root.ZIndex = 58
    self.Root.Size = fill
    self.Root.Parent = UI.Root

    self.Inventory = Windows.ForService(self.Root, 'Morrowind.InventoryBarter')
    self.Shop = ItemList.new()
    self:CreateShop()

    self.Quantity = Quantity.new()
    self.Quantity.Confirmed.Event:Connect(function(selection) self:Move(selection) end)
    self.Quantity.Slider.Root.KeyDown:Connect(function(event)
        if event.ScanCodeName == 'Return' and not event.IsRepeat then
            self.Quantity:Accept()
        end
    end)
    self.Quantity.Slider.Root.GamepadButtonDown:Connect(function(event)
        if event.ButtonName == 'a' then
            self.Quantity:Accept()
        end
    end)

    self.Tooltip = UI.Morrowind.Tooltip.new(self.Root)
    self.View = TooltipView.new(self.Tooltip)
    self:BindList(self.Inventory.Player, 3)
    self:BindList(self.Shop, 2)

    self.Inventory.Doll.Highlighted.Event:Connect(function(item) self:Inspect(item) end)
    self.Inventory.Doll.Activated.Event:Connect(function(item)
        if item then
            self:Select(item, 3)
        end
    end)

    local function UpdateModifiers(event)
        self.Control = event.Control
        self.Shift = event.Shift
    end

    Services.UserInputService.KeyDown:Connect(UpdateModifiers, self.Root)
    Services.UserInputService.KeyUp:Connect(UpdateModifiers, self.Root)
    -- A remote client can receive the private page and its referenced objects in different frames.
    local function OnStockChanged(object)
        if self.Page and self.Page.Items[object.Id] ~= nil then
            self.StockChanged = true
        end
    end

    self.Added = Services.WorldService.ObjectAdded:Connect(OnStockChanged)
    self.Removed = Services.WorldService.ObjectRemoved:Connect(OnStockChanged)
    self.Capture = Services.UIService:CaptureInput(self.Root, {Pause = true})

    return self
end

function Barter:CreateShop()
    local window = UI.Morrowind.TitledWindow.new(self.Target.Name, {MinimumWidth = 345, MinimumHeight = 253})
    local root = window.Root

    self.Window = window
    root.Name = 'Barter'
    root.Overlay = true
    root.Parent = self.Root
    root.PointerDown:Connect(function() root:BringToFront() end)
    window.UseSavedBounds('Morrowind.Barter')

    local body = Layout.Grid(root:FindFirstDescendantByName('InnerContent'), {GridTrack.Fraction(1)},
        {GridTrack.Auto(), GridTrack.Fraction(1), GridTrack.Pixels(24), GridTrack.Pixels(84)},
        UI.Insets.new(6, 6, 6, 6))
    body.GridRowGap = 5

    Windows.AddBrowser(body, self.Shop)
    self:CreateFooter(body)
end

local function CreateRow(parent, row)
    local strip = Layout.Grid(parent, {GridTrack.Pixels(38), GridTrack.Pixels(140), GridTrack.Fraction(1)},
        {GridTrack.Fraction(1)})
    strip.GridRow = row
    strip.GridColumnGap = 6

    return strip
end

local function AddLabel(row, column)
    local label = Controls.CreateLabel(row, '')
    label.GridColumn = column
    label.TextAlignH = if column == 3 then Enum.Alignment.End else Enum.Alignment.Start
    label.Size = fill

    return label
end

local function AddAdjustment(row, text, callback)
    local button = UI.Morrowind.Button.new()
    button.Root.Size = fill
    button.Root.GridColumn = 1
    button.Label.Text = text
    button.Root.Parent = row
    button.Activated:Connect(callback)
end

function Barter:CreateFooter(parent)
    local footer = Layout.Grid(parent, {GridTrack.Fraction(1)}, table.create(3, GridTrack.Pixels(24)))
    footer.GridRow = 4
    footer.GridRowGap = 6

    local first = CreateRow(footer, 1)
    local second = CreateRow(footer, 2)

    AddAdjustment(first, '+', function() self:Adjust(1) end)
    AddAdjustment(second, '-', function() self:Adjust(-1) end)

    self.Total = AddLabel(first, 2)
    self.Gold = AddLabel(first, 3)
    self.SellerGold = AddLabel(second, 3)

    self.Amount = UI.TextBox.new()
    self.Amount.Name = 'OfferAmount'
    self.Amount.GridColumn = 2
    self.Amount.Size = fill
    self.Amount.Parent = second
    self.Amount.TextChanged:Connect(function(text) self:EditAmount(text) end)
    self.Amount.Submitted:Connect(function() self:Offer() end)

    local buttons = Layout.Grid(footer, {GridTrack.Auto(), GridTrack.Fraction(1), GridTrack.Auto(), GridTrack.Auto()},
        {GridTrack.Fraction(1)})
    buttons.GridRow = 3
    buttons.GridColumnGap = 6

    self.MaxSale = Controls.CreateButton(buttons, Caption('sMaxSale', 'Max Sale'))
    self.MaxSale.Root.GridColumn = 1
    self.MaxSale.Activated:Connect(function() self:SetBalance(self.Page.Data.MerchantGold) end)

    self.OfferButton = Controls.CreateButton(buttons, Caption('sOffer', 'Offer'))
    self.OfferButton.Root.GridColumn = 3
    self.OfferButton.Activated:Connect(function() self:Offer() end)

    self.CancelButton = Controls.CreateButton(buttons, Caption('sCancel', 'Cancel'))
    self.CancelButton.Root.GridColumn = 4
    self.CancelButton.Activated:Connect(function() self:Cancel() end)
end

function Barter:SetBalance(value)
    self.Balance = math.clamp(value, -maxGold, maxGold)
    self.Total.Text = if self.Balance < 0 then Caption('sTotalCost', 'Total Cost') else Caption('sTotalSold', 'Total Sold')
    self.Amount.Text = tostring(math.abs(self.Balance))
end

function Barter:EditAmount(text)
    if text == '' or text == '-' then
        return
    end

    local value = tonumber(text)

    if not value or not string.match(text, '^%-?%d+$') then
        self:SetBalance(self.Balance)
    elseif value ~= 0 then
        self:SetBalance(if self.Balance < 0 then -value else value)
    end
end

function Barter:GetBalance()
    return if (tonumber(self.Amount.Text) or 0) == 0 then 0 else self.Balance
end

function Barter:Adjust(delta)
    local value = self:GetBalance()
    self:SetBalance(if value < 0 then value - delta else value + delta)
end

function Barter:Show(page)
    if self.Page and self.Page.Revision == page.Revision then
        return
    end

    local data = page.Data
    self.Page = page
    self.Waiting = false
    self.Tooltip:Hide()

    -- Preserve manual bargaining adjustments as items move between the two lists.
    self:SetBalance(self:GetBalance() + data.Balance - self.Quote)
    self.Quote = data.Balance
    self.Gold.Text = Caption('sYourGold', 'Your Gold') .. ' ' .. data.Gold
    self.SellerGold.Text = Caption('sSellerGold', 'Seller Gold') .. ' ' .. data.MerchantGold

    if page.Text ~= '' then
        MessageStack.Get():Show(page.Text)
    end

    self:RefreshItems()
end

function Barter:RefreshItems()
    local player = NewPreview()
    local shop = NewPreview()
    local inventory = self.Actor.Inventory

    for _, item in inventory:GetItems() do
        local sold = -(self.Page.Items[item.Id] or 0)

        AddStack(player, item, item.Count - sold, false)
        AddStack(shop, item, sold, true)
        player.Weight -= item.Weight * sold

        if sold == item.Count and item.EquippedSlot then
            table.insert(player.HiddenSlots, item.EquippedSlot)
        end
    end

    local wares = {}
    self.StockChanged = false

    for id, bought in self.Page.Items do
        if bought >= 0 then
            local item = Services.WorldService:GetObjectById(id)

            if item and item.IsValid and item.Record then
                table.insert(wares, item)
            end
        end
    end

    for _, group in Stock.Group(wares) do
        local item = group.First
        local bought = self.Page.Items[item.Id]

        AddStack(shop, item, group.Count - bought, false)
        AddStack(player, item, bought, true)
        player.Weight += item.Weight * bought
    end

    self.Revision = inventory.Revision
    self.PlayerPreview = player
    self.ShopPreview = shop
end

function Barter:Inspect(item, anchor)
    if not item or not item.IsValid or self.Quantity.Selection then
        self.Tooltip:Hide()
        return
    end

    -- The paper doll reports every pointer movement, including within the same slot.
    if self.Inspected == item and self.Tooltip.Anchor == anchor and self.Tooltip.Elapsed then
        return
    end

    self.Inspected = item
    self.Tooltip:ShowAfterDelay(anchor, function()
        if item.IsValid and not self.Quantity.Selection then
            self.View:RenderItem(item, false, false)
        else
            self.Tooltip:Hide()
        end
    end)
end

function Barter:BindList(list, action)
    list.Highlighted.Event:Connect(function(item, active, anchor)
        self:Inspect(if active then item else nil, anchor)
    end)

    list.Activated.Event:Connect(function(item) self:Select(item, action) end)
end

function Barter:Select(item, action)
    if self.Waiting or self.Quantity.Selection or not item or not item.IsValid then
        return
    end

    local source = if action == 2 then self.ShopPreview else self.PlayerPreview
    local count = source.Counts[item]

    if not count then
        return
    end

    local selection = {Item = item, Action = action, Maximum = count, Count = if self.Control then 1 else count}

    self.Tooltip:Hide()

    if count > 1 and not self.Shift and not self.Control then
        local title = if action == 2 then Caption('sQuanityMenuMessage02', 'Buy') else Caption('sQuanityMenuMessage01', 'Sell')
        self.Quantity:Open(selection, title)
    else
        self:Move(selection)
    end
end

function Barter:Move(selection)
    local item = selection.Item

    if item.IsValid and not self.Waiting then
        self.Waiting = self.Submit(selection.Action, item.Id .. ' ' .. selection.Count)

        if self.Waiting then
            ItemSounds.PlayPickup(item.Record)
        end
    end
end

function Barter:Offer()
    if not self.Waiting and not self.Quantity.Selection then
        self.Waiting = self.Submit(4, tostring(self:GetBalance()))
    end
end

function Barter:Cancel()
    if self.Quantity.Selection then
        self.Quantity:Cancel()
    elseif not self.Waiting then
        self.Waiting = self.Submit(1)
    end
end

function Barter:Update()
    local inventory = self.Actor.Inventory

    if self.StockChanged or inventory.Revision ~= self.Revision then
        self:RefreshItems()
    end

    self.Inventory:UpdatePlayer(self.Actor, self.PlayerPreview)
    self.Shop:Update(inventory, self.ShopPreview)
end

function Barter:Destroy()
    self.Added:Disconnect()
    self.Removed:Disconnect()
    self.Quantity:Cancel()
    self.Quantity.Dialog.Root:Destroy()
    self.Inventory.Doll:Release()
    self.Capture:Release()
    self.Root:Destroy()
end

return table.freeze(Barter)
