local Services = Numidium.Services
local MapController = require('scripts.numidium-v2.morrowind.map_controller')
local Controller = require('scripts.numidium-v2.morrowind.ui.inventory.controller')
local HUD = require('scripts.numidium-v2.morrowind.ui.hud.controller')
local shared = MapController.new()
local hud = HUD.new(shared)
-- Leave room for two rows even when the extra HUD test items require a scrollbar.
Services.UIService:SetWindowBounds('Morrowind.Inventory', 0, 0, 0.6, 0.6)
local controller = Controller.new(shared)
local windows = controller.Windows
local doll = windows.Doll
local list = windows.Player
local actor = Services.PlayerService.LocalPlayer.Actor
local frame = 0
local helmetHit
local placeholder
local search

hud:Mount()
controller:Mount()

local ItemSounds = require('scripts.numidium-v2.morrowind.item_sounds')
local records = Numidium.Morrowind.Records
local changes = {}
local left = hud.BottomLeft
local magicChanges = 0
Services.CombatService.SelectedMagicChanged:Connect(function()
    magicChanges += 1
end)

local function FindStack(id)
    for _, item in actor.Inventory:GetItems() do
        if item.Record.RecordId == id then
            return item
        end
    end

    error('Missing test item ' .. id)
end

local function CheckHudWidget(widget, x, bottom, width, height)
    local position = widget.AbsolutePosition
    local size = widget.AbsoluteSize

    assert(widget.Visible and position.X == x and position.Y == Numidium.UI.Root.AbsoluteSize.Y - bottom
        and size.X == width and size.Y == height,
        widget.Name .. ' at ' .. position.X .. ',' .. position.Y .. ' size ' .. size.X .. 'x' .. size.Y)
end

local function CheckHud()
    local bars = left.Vitals.Bars
    CheckHudWidget(bars.Health.Root, 12, 53, 65, 12)
    CheckHudWidget(bars.Magicka.Root, 12, 38, 65, 12)
    CheckHudWidget(bars.Fatigue.Root, 12, 23, 65, 12)
    CheckHudWidget(left.Weapon.Root, 81, 53, 36, 42)
    CheckHudWidget(left.Magic.Root, 121, 53, 36, 42)
    CheckHudWidget(left.Weapon.Slot.Status.Root, 81, 17, 36, 6)
    CheckHudWidget(left.Magic.Slot.Status.Root, 121, 17, 36, 6)
    assert(bars.Health.Current == math.floor(actor.Morrowind.Stats.Health.Current))
    assert(left.Weapon.Slot.Icon.Source == 'icons/k/stealth_handtohand.dds')
    assert(left.Magic.Slot.Icon.Source == '' and left.Magic.Slot.Status.Current == 0)
    assert(not left.Sneak.Root.Visible and not left.Enemy.Root.Visible)
end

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

local function Equip(item)
    controller:SelectItem(item, {ButtonName = 'Left'})
    controller:OnDollActivated(nil)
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
        local minimumWidths = {Stats = 406, Magic = 290, Map = 212}

        for _, panel in windows.Panels do
            assert(panel.Window.Root.Visible, panel.Name .. ' is hidden')
            assert(panel.Tooltip.Root.Parent == windows.Root, 'Tooltips must extend outside their windows')
            assert(panel.Window.Root.Overlay, panel.Name .. ' must isolate its text and backgrounds')
            assert(panel.Window.Root.AbsoluteSize.X >= minimumWidths[panel.Name], panel.Name .. ' too narrow')
        end

        local window = windows.PlayerWindow
        local pin = assert(window.Root:FindFirstDescendantByName('Pin'))
        local center = window.Heading.AbsolutePosition.X + window.Heading.AbsoluteSize.X / 2

        assert(not controller.Feedback.Item, 'Opening inventory showed a tooltip without hovering')
        assert(windows.Root.Visible and pin.Parent ~= window.Heading.Parent)
        assert(math.abs(center - window.Root.AbsolutePosition.X - window.Root.AbsoluteSize.X / 2) <= 1)
        assert(list.Scroll.Content.AbsoluteSize.X >= list.Root.AbsoluteSize.X, 'Empty grid cannot receive clicks')

        search = assert(window.Root:FindFirstDescendantByName('Filter'))
        placeholder = assert(window.Root:FindFirstDescendantByName('SearchPlaceholder'))
        assert(placeholder.Visible and placeholder.Text == 'Search...' and search.Text == '')
        search:Focus()
        CheckPortrait()
        assert(windows.Weight.Fill.Size.XScale > 0)
        assert(list.Items[1]:IsA('Weapon'), 'Weapons should precede other unequipped items')
        assert(list.Slots[2].Root.GridRow == 2 and list.Slots[2].Root.GridColumn == 1)

        for _, item in list.Items do
            if item.Record.RecordId == 'iron_helmet' then
                Equip(item)
                return
            end
        end

        error('No helmet in the test inventory')
    elseif frame == 20 then
        assert(not placeholder.Visible, 'Search hint visible while focused')
        search.Text = 'helm'
        list:FocusFirst()
    elseif frame == 28 then
        assert(not placeholder.Visible, 'Search hint covered a query')
        search:Focus()
    elseif frame == 34 then
        search.Text = ''
        list:FocusFirst()
    elseif frame == 38 then
        local stats, magic, map = windows.Panels[1], windows.Panels[2], windows.Panels[3].Map
        CheckHud()
        assert(hud.Root.Visible and hud.Minimap.Root.Visible and hud.Effects.Frame.Visible)
        assert(hud.Minimap.Canvas.Controller == map.Controller and not hud.Minimap.Canvas.Pending)
        assert(hud.Minimap.Canvas.MarkerLayer:FindFirstChildByName('DoorMarker'), 'Missing HUD door markers')
        assert(hud.Effects.Key == magic.Effects.Key, 'Inconsistent active effects')
        local effects = hud.Effects
        local character = {ActiveEffects = {{Id = 'FireDamage'}, {Id = 'RestoreHealth'}, {Id = 'RestoreMagicka'}}}

        effects:Update({Morrowind = character})
        assert(effects.Frame.AbsoluteSize.X == 52 and effects.Frame.AbsoluteSize.Y == 20)
        assert(effects.Row.Padding.Left == 2 and effects.Row.Padding.Right == 2)

        character.ActiveEffects = {}
        effects:Update({Morrowind = character})
        assert(effects.Frame.AbsoluteSize.X == 0, 'Empty HUD effect border was left visible')
        effects:Update(actor)

        assert(stats.Window.Heading.Text == actor.Name)
        assert(stats.Values.Strength.Field.Text ~= '' and stats.Values.Block.Field.Text ~= '')
        assert(stats.Scroll.Content.AbsoluteSize.Y > 0)
        assert(map.Width and map.Width > 0 and map.Arrow.Visible and not map.World, 'Missing local map')
        local state = assert(Services.MapService:GetState())
        local x, y = Services.MapService:ProjectLocal(actor.Position.X, actor.Position.Y)
        assert(math.abs(x - state.X) < 0.02 and math.abs(y - state.Y) < 0.02, 'Incorrect interior projection')
        assert(Services.MapService:GetFogOpacity(x, y) < 0.1, 'Player area still covered by fog')
        assert(next(map.Controller.Doors), 'No replicated doors available')
        local door = assert(map.MarkerLayer:FindFirstChildByName('DoorMarker'), 'No visible door markers')
        assert(door.AbsoluteSize.X == 8 and door.AbsoluteSize.Y == 8)
        assert(map.MarkerWidgets[1].Icon.ColorTint:asHex() == Numidium.UI.Morrowind.Constants.TextColor:asHex())
        assert(windows.PlayerWindow.Root.Overlay and windows.ContainerWindow.Root.Overlay)
        assert(map.Images.AbsoluteSize.X > 0 and map.Images.AbsoluteSize.Y > 0, 'Map canvas collapsed')
        windows.Panels[3]:ToggleView()
        local ring

        for _, entry in magic.Buttons do
            if entry.Item and entry.Item.Record.RecordId == 'ring_keley' then
                ring = entry
            end
        end

        assert(ring and string.find(ring.Button.Label.Text, '/'), 'Missing magic item')
        magic.Filter.Text = 'no_such_spell_xyz'
        Services.CombatService:SelectMagic(nil, ring.Item)
    elseif frame == 41 then
        local magic, map = windows.Panels[2], windows.Panels[3].Map
        assert(map.World and map.Width > 32 and map.Height > 32, 'Missing world texture')
        assert(#magic.Buttons == 0, 'Magic search left ' .. #magic.Buttons .. ' entries')
        assert(magic.Selected and magic.Selected.Item.Record.RecordId == 'ring_keley', 'Selection lost during search')
        assert(magic.Window.Heading.Text == magic.Selected.Name)
        assert(magicChanges == 1 and left.Magic.Item == magic.Selected.Item)
        local status = left.Magic.Slot.Status
        local charge = magic.Selected.Item.Record.Enchantment.Charge
        assert(status.Maximum == charge and status.Current == charge,
            'Ring charge ' .. status.Current .. '/' .. status.Maximum .. ' raw ' .. magic.Selected.Item.Charge)
        assert(left.Selection.Root.Visible and left.Selection.Root.Text == magic.Selected.Name)
        magic.Filter.Text = ''
        Services.CombatService:SelectMagic(nil)
        windows.Panels[3]:ToggleView()
    elseif frame == 46 then
        assert(magicChanges == 2 and left.Magic.Slot.Status.Current == 0)
        local map = windows.Panels[3].Map
        assert(not map.World and map.State and map.Width > 0)
        Services.MapService:SetNote(map.State.X, map.State.Y, 'Test note')
        local found

        for _, marker in Services.MapService:GetNotes() do
            if marker.Name == 'Test note' then
                found = marker
            end
        end

        assert(found, 'Missing map annotation')
        Services.MapService:SetNote(found.X, found.Y, '')
        windows:CyclePanel(1)
        windows:CyclePanel(1)
    elseif frame == 48 then
        assert(Services.UIService:GetFocusedWidget() == windows.Panels[2].Window.Root,
            'Cycling did not focus the raised magic window')
        windows.PlayerWindow.Root:BringToFront()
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

        Equip(carried.Item)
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
                Equip(item)
                return
            end
        end

        error('No shirt in the test inventory')
    elseif frame == 270 then
        assert(actor.Equipment:GetItem('Shirt'), 'Could not equip the shirt while paused')
        Services.CombatService:SelectMagic(nil, FindStack('sc_hellfire'))
    elseif frame == 280 then
        assert(left.Magic.Item == FindStack('sc_hellfire'))
        assert(left.Magic.Slot.Status.Current == 1 and left.Magic.Slot.Status.Maximum == 1)
        windows.Panels[2]:Cycle(actor, -1)
    elseif frame == 310 then
        local selected = windows.Panels[2].Selected
        assert(selected and selected.Item and selected.Item.Record.RecordId == 'ring_keley',
            'Reverse cycling should select the enchanted ring')
        assert(selected.Item.EquippedSlot, 'Selecting a wearable magic item should equip it')
        controller:Close()
        Services.InventoryViewService:SetPinned(true, 'Stats')
        Services.CombatService:SelectMagic('voice of the emperor')
    elseif frame == 325 then
        assert(not left.Vitals.Root.Visible)
        CheckHudWidget(left.Weapon.Root, 12, 53, 36, 42)
        CheckHudWidget(left.Magic.Root, 52, 53, 36, 42)
        assert(left.Magic.Spell and left.Magic.Spell.Type == Numidium.Morrowind.Enum.SpellType.Power)
        assert(left.Magic.Slot.Status.Current == 1 and left.Magic.Slot.Icon.Source ~= '')

        Services.InventoryViewService:SetPinned(false, 'Stats')
        Services.CombatService:SelectMagic('fire bite')
    elseif frame == 342 then
        assert(left.Magic.Spell and left.Magic.Slot.Status.Maximum == 100)
        assert(left.Magic.Slot.Status.Current >= 0 and left.Magic.Slot.Status.Current <= 100)
        assert(string.find(left.Magic.Slot.Icon.Source, '/b_', 1, true), left.Magic.Slot.Icon.Source)
        Services.CombatService:SelectMagic(nil)

        assert(Services.InventoryService:Request('Use', FindStack('iron dagger'), 1, nil, 'CarriedRight'))
    elseif frame == 367 then
        local item = assert(actor.Equipment:GetItem('CarriedRight'))
        assert(left.Weapon.Item == item and left.Weapon.Slot.Status.Maximum == item.Record.Health)
        assert(left.Weapon.Slot.Status.Current == item.Condition, 'Dagger condition changed')
        assert(left.Selection.Root.Text == item.Name, 'Unexpected weapon label ' .. left.Selection.Root.Text)
        assert(left.Magic.Slot.Icon.Source == '' and left.Magic.Slot.Status.Current == 0)

        left.Enemy:OnOutcome(actor, 'Miss', 75)
        left.Enemy:Update(0)
        assert(left.Enemy.Root.Visible and left.Enemy.Bar.Current == 75)
        left.Enemy:OnOutcome(actor, 'HealthChanged', 40)
        left.Enemy:Update(left.Enemy.Duration + 1)
        assert(not left.Enemy.Root.Visible and left.Enemy.Bar.Current == 40)
        assert(Services.InventoryService:Request('Unequip', item, 1, nil, 'CarriedRight'))
    elseif frame == 378 or frame == 400 then
        assert(not left.Weapon.Item and left.Weapon.Slot.Status.Current == 0)
        local tool = FindStack(if frame == 378 then 'pick_apprentice_01' else 'probe_apprentice_01')
        assert(Services.InventoryService:Request('Use', tool, 1, nil, 'CarriedRight'))
    elseif frame == 389 or frame == 411 then
        local tool = FindStack(if frame == 389 then 'pick_apprentice_01' else 'probe_apprentice_01')
        local status = left.Weapon.Slot.Status
        assert(actor.Equipment:GetItem('CarriedRight') == tool, 'Did not equip ' .. tool.Name)
        assert(left.Weapon.Item == tool, 'Stale weapon slot for ' .. tool.Name)
        assert(status.Maximum == tool.Record.Uses and status.Current == tool.Condition,
            tool.Name .. ' shows ' .. status.Current .. '/' .. status.Maximum .. ' expected '
                .. tool.Condition .. '/' .. tostring(tool.Record.Uses))

        if frame == 389 then
            assert(Services.InventoryService:Request('Unequip', tool, 1, nil, 'CarriedRight'))
        else
            print('EQUIPMENT_PASSED')
        end
    end
end)
