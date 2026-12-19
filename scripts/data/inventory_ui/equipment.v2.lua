local Services = Numidium.Services
local Controller = require('scripts.numidium-v2.morrowind.ui.inventory.controller')
local controller = Controller.new()
local windows = controller.Windows
local doll = windows.Doll
local list = windows.Player
local actor = Services.PlayerService.LocalPlayer.Actor
local frame = 0
local helmetHit
local placeholder

controller:Mount()

local ItemSounds = require('scripts.numidium-v2.morrowind.item_sounds')
local records = Numidium.Morrowind.Records
local changes = {}

local function CheckSounds(record, family)
    local up = ItemSounds.GetPickupSound(record)
    local down = ItemSounds.GetDropSound(record)

    assert(up == family .. ' Up' and records.Sounds:Get(up), tostring(up) .. ' for ' .. family)
    assert(down == family .. ' Down' and records.Sounds:Get(down), tostring(down) .. ' for ' .. family)
end

CheckSounds(records.Armor:Get('iron_helmet'), 'Item Armor Heavy')
CheckSounds(records.Weapons:Get('iron dagger'), 'Item Weapon Shortblade')
CheckSounds(records.Weapons:Get('iron war axe'), 'Item Weapon Blunt')
CheckSounds(records.Clothing:Get('common_ring_01'), 'Item Ring')
CheckSounds(records.Clothing:Get('expensive_shirt_01'), 'Item Clothes')
CheckSounds(records.Miscellaneous:Get('gold_025'), 'Item Gold')
CheckSounds(records.Ingredients:Get('ingred_bread_01'), 'Item Ingredient')
CheckSounds(records.Books:Get('bk_firmament'), 'Item Book')

Services.InventoryService.TransactionCommitted:Connect(function(event)
    if event.Action == 'Equip' or event.Action == 'Unequip' then
        assert(event.ActorId == actor.Id and not event.Acquired)
        assert(table.isfrozen(event) and table.isfrozen(event.Items) and table.isfrozen(event.Items[1]))
        assert(event.Items[1].Count == 1 and event.Sequence > 0)
        table.insert(changes, event)
    end
end)

local function FindHelmet()
    local size = doll.Root.AbsoluteSize

    for y = 1, 25 do
        local point = {LocalX = size.X / 2, LocalY = size.Y * y / 100, ButtonName = 'Left'}
        local item = doll:Pick(point)

        if item and item.EquippedSlot == 'Helmet' then
            return point
        end
    end

    error('Could not pick the equipped helmet on the paper doll')
end

local function CheckPortrait()
    local size = doll.Root.AbsoluteSize
    assert(size.X > 0 and math.abs(size.Y - 2 * size.X) <= 1, 'Unexpected paper doll proportions')
    assert(doll.Viewport.Texture.Height == doll.Viewport.Texture.Width * 2)
end

Services.RunService.PreRender:Connect(function()
    frame += 1

    if frame == 5 then
        controller.Requested = true
    elseif frame == 9 then
        local window = windows.PlayerWindow
        local pin = assert(window.Root:FindFirstDescendantByName('Pin'))
        local center = window.Heading.AbsolutePosition.X + window.Heading.AbsoluteSize.X / 2

        assert(not controller.Feedback.Item, 'Opening inventory showed a tooltip without hovering')
        assert(windows.Root.Visible and pin.Parent ~= window.Heading.Parent)
        assert(math.abs(center - window.Root.AbsolutePosition.X - window.Root.AbsoluteSize.X / 2) <= 1)
        assert(list.Scroll.Content.AbsoluteSize.X >= list.Root.AbsoluteSize.X, 'Empty grid cannot receive clicks')

        placeholder = assert(window.Root:FindFirstDescendantByName('SearchPlaceholder'))
        assert(placeholder.Visible and placeholder.Text == 'Search...' and windows.Search.Text == '')
        windows.Search:Focus()
        CheckPortrait()
        assert(windows.Weight.Fill.Size.XScale > 0)
        assert(list.Items[1]:IsA('Weapon'), 'Weapons should precede other unequipped items')
        assert(list.Slots[2].Root.GridRow == 2 and list.Slots[2].Root.GridColumn == 1)

        for _, item in list.Items do
            if item.Record.RecordId == 'iron_helmet' then
                controller:SelectItem(item, {Clicks = 2})
                return
            end
        end

        error('No helmet in the test inventory')
    elseif frame == 20 then
        assert(not placeholder.Visible, 'Search hint visible while focused')
        windows.Search.Text = 'helm'
        list:FocusFirst()
    elseif frame == 28 then
        assert(not placeholder.Visible, 'Search hint covered a query')
        windows.Search:Focus()
    elseif frame == 34 then
        windows.Search.Text = ''
        list:FocusFirst()
    elseif frame == 50 then
        assert(placeholder.Visible, 'Empty search hint did not return on blur')
        local helmet = assert(actor.Equipment:GetItem('Helmet'), 'Equip request failed')
        assert(list.Items[1] == helmet, 'Equipped gear should be first')
        assert(#changes == 1 and changes[1].Action == 'Equip' and changes[1].Items[1].Record == helmet.Record)
        helmetHit = FindHelmet()
        doll:OnPointerMove(helmetHit)
        assert(controller.Feedback.Item == helmet)
    elseif frame == 145 then
        assert(controller.Feedback.Tooltip.Root.Visible, 'No equipped item tooltip')
        local tooltipSize = controller.Feedback.Tooltip.Root.AbsoluteSize
        assert(tooltipSize.X >= 60 and tooltipSize.Y >= 54, 'Tooltip did not fit its details')

        doll:OnPointerDown(helmetHit)
        doll:OnPointerUp(helmetHit)
        assert(controller.Selection and controller.Feedback.Icon.Visible, 'Missing cursor item on click')
    elseif frame == 180 then
        assert(not actor.Equipment:GetItem('Helmet'), 'Click did not unequip helmet')
        assert(#changes == 2 and changes[2].Action == 'Unequip')
        assert(list.Items[1]:IsA('Weapon'))
        local carried = assert(controller.Selection, 'Unequip reply cleared the cursor item')

        assert(carried.Item.Record.RecordId == 'iron_helmet' and carried.Revision == carried.Item.Revision)
        assert(controller.Feedback.Icon.Visible)
        controller:DropOnList(list)
        assert(not controller.Selection and not controller.Feedback.Icon.Visible)
        assert(carried.Item.Parent == actor.Inventory)

        controller:SelectItem(carried.Item, {Clicks = 2})
    elseif frame == 201 then
        local point = FindHelmet()

        doll:OnPointerDown(point)
        doll:OnPointerUp(point)
        controller:DropOnList(list)
        assert(not controller.Selection and not controller.Feedback.Icon.Visible)
    elseif frame == 226 then
        assert(not actor.Equipment:GetItem('Helmet'))
        assert(not controller.Selection and not controller.Feedback.Icon.Visible, 'Unequip revived a cancelled drag')
        windows.PlayerWindow.Root.Size = Numidium.UI.LayoutVector.new(0, 370, 0, 460)
    elseif frame == 240 then
        CheckPortrait()

        for _, item in list.Items do
            if item.Record.RecordId == 'expensive_shirt_01' then
                controller:SelectItem(item, {Clicks = 2})
                return
            end
        end

        error('No shirt in the test inventory')
    elseif frame == 270 then
        assert(actor.Equipment:GetItem('Shirt'), 'Could not equip the shirt while paused')
        controller:Close()
        print('EQUIPMENT_PASSED')
    end
end)
