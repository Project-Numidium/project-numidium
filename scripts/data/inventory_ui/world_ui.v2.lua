local MapController = require('scripts.numidium-v2.morrowind.map_controller')
local Controller = require('scripts.numidium-v2.morrowind.ui.inventory.controller')
local ItemSounds = require('scripts.numidium-v2.morrowind.item_sounds')
local Services = Numidium.Services
local actor = Services.PlayerService.LocalPlayer.Actor
local controller = Controller.new(MapController.new())

controller:Mount()

local transfers = {}
local acquired = {}

Services.InventoryService.TransactionCommitted:Connect(function(event)
    if event.Action == 'Transfer' or event.Action == 'Drop' then
        table.insert(transfers, event)
    end
end)
Services.InventoryService.ItemsAcquired:Connect(function(event)
    table.insert(acquired, event)
end)

local Dialogue = require('scripts.numidium-v2.morrowind.ui.dialogue')
local dialogue = Dialogue.new()

dialogue:Mount()
assert(Services.InteractionService:GetCurrent() == nil)
assert(Services.TimeService:GetTime().SimulationSeconds >= 0)
assert(Services.InteractionViewService:GetPage() == nil)
assert(not Services.InteractionViewService:Choose(0, 0))
assert(actor.Morrowind and actor.Encumbrance ~= nil)

local function FindItem(record)
    for _, item in actor.Inventory:GetItems() do
        if item.Record.RecordId == record then
            return item
        end
    end

    error('Missing test item ' .. record)
end

-- Taking a split stack back does not implicitly merge the two SERVER objects.
local function CountItems(record)
    local count = 0

    for _, item in actor.Inventory:GetItems() do
        if item.Record.RecordId == record then
            count += item.Count
        end
    end

    return count
end

local function FindCrate()
    for _, child in actor.Parent:GetChildren() do
        if child:IsA('Container') and child.Record.RecordId == 'crate_02' then
            local player, crate = actor.Position, child.Position

            if math.abs(player.X - crate.X) + math.abs(player.Y - crate.Y) < 150 then
                return child
            end
        end
    end

    error('Missing test container')
end

local viewport = Services.RenderTextureService:CreateViewport(200, 300)
local image = Numidium.UI.ImageLabel.new()
local texture = viewport.Texture

image.Source = texture
image.Size = Numidium.UI.LayoutVector.new(0, 200, 0, 300)
image.Parent = Numidium.UI.Root

local group = viewport.Root:AddGroup('Items')
local node = group:AddGroup('Nested')

node.Parent = viewport.Root
assert(node.Parent == viewport.Root and viewport.Root:FindFirstChildByName('Nested') == node)
assert(not pcall(function() group.Parent = group end))

local mesh = group:AddModel('meshes/n/ingred_bread_01.nif')

mesh.Position = Numidium.Vector3.new(0, 0, 70)
group.Rotation = Numidium.Quaternion.FromEulerAngles(0, 0, -0.3)
group.Scale = Numidium.Vector3.new(2, 2, 2)
local transform = group.Transform
assert(transform.Rotation == group.Rotation and transform.Position == group.Position)
group.Transform = Numidium.Transform.new(Numidium.Vector3.One, Numidium.Quaternion.Identity)
assert(group.Position == Numidium.Vector3.One and group.Rotation == Numidium.Quaternion.Identity)
assert(group.Scale == Numidium.Vector3.One * 2)
group.Transform = transform
assert(group.Transform == transform)
viewport.AmbientColor = Numidium.Colors:FromRGB(140, 140, 140)
viewport.Camera.Position = Numidium.Vector3.new(0, 700, 71)
viewport.Camera.Target = Numidium.Vector3.new(0, 0, 71)
viewport.Camera.Orthographic = true
viewport.Camera.OrthographicHeight = 180
viewport.Animated = true

local function TestQuantity()
    controller:SelectItem(FindItem('ingred_bread_01'), {})
    assert(controller.Quantity.Selection)
    controller.Quantity.Slider.Value = 2
    controller.Quantity:Accept()
    assert(controller.Selection.Count == 2)
    controller:CancelSelection()
    assert(not controller.Selection and not controller.Feedback.Icon.Visible)
end

local function TestPicking()
    local hit = viewport:Pick(.5, .5)
    local doll = controller.Windows.Doll

    assert(hit and hit.Node.Kind == 'Player')
    assert(doll.Viewport and doll.Viewport:Pick(.5, .5))
    assert(not pcall(function() node.Parent = doll.Viewport.Root end))

    for y = 1, 25 do
        local part = doll.Viewport:Pick(.5, y / 100)

        if part and part.EquipmentSlot == 'Helmet' then
            return
        end
    end

    error('Helmet was not pickable')
end

local function TestTransfer()
    assert(controller.Container and controller.Container.IsResolved)
    controller.Control = true
    controller:SelectItem(FindItem('ingred_bread_01'), {})
    controller:DropOnList(controller.Windows.Container)
end

local function TestTakeAll()
    local carried = FindItem('ingred_bread_01')
    local stored = controller.Windows.Container.Items[1]

    assert(stored and stored.Id ~= carried.Id)
    assert(stored.Count == 1 and carried.Count == 2)
    controller:Request('TakeAll', controller.Container)
end

local function ProjectWorldItem(record, x)
    local width, height = Numidium.UI.GetViewportSize()

    for _, item in actor.Parent:GetChildren() do
        if item:IsA('Item') and item.Record.RecordId == record and item.Position.X == x then
            local minimum, maximum = item:GetBoundingBox()
            local point = assert(Services.RenderService:ViewportPointFromWorld((minimum + maximum) / 2))

            return item, point.X * width, point.Y * height
        end
    end

    error('Missing world item ' .. record)
end

local function ClickWorldItem(record, x)
    local item, px, py = ProjectWorldItem(record, x)

    controller:PickupInWorld(px, py)
    return item
end

local function TestWorldHover()
    local feedback = controller.Feedback
    local tooltip = feedback.Tooltip
    local first, x, y = ProjectWorldItem('bk_firmament', 153)
    local second, otherX, otherY = ProjectWorldItem('bk_firmament', 193)

    assert(Services.SettingsService.Interface.TooltipDelay == 1)
    controller:UpdateWorldHover(x, y)
    assert(feedback.InWorld and feedback.Item == first)
    tooltip:Update(0.75)
    assert(not tooltip.Root.Visible)

    -- Moving across the same mesh keeps the timer. A second copy starts a new one.
    controller:UpdateWorldHover(x + 1, y)
    tooltip:Update(0.25)
    assert(tooltip.Root.Visible)
    controller:UpdateWorldHover(otherX, otherY)
    assert(feedback.Item == second and not tooltip.Root.Visible and tooltip.Elapsed == 0)

    controller:UpdateWorldHover(100, 450)
    assert(not feedback.Item and not tooltip.Elapsed)
    controller:UpdateWorldHover(x, y)
end

local book
local breadStack

-- Give the renderer and the private SERVER time to commit before checking their results.
local frame = 0

Services.RunService.PreRender:Connect(function()
    frame += 1

    if frame == 1 then
        controller.Requested = true
    elseif frame == 2 then
        local notice = dialogue.Messages.Messages[1]

        assert(notice and notice.Text == 'Native notification test', 'Missing native message')
        TestQuantity()
    elseif frame == 3 then
        controller:SelectItem(FindItem('iron_helmet'), {Clicks = 2})
        viewport:Resize(260, 400)
        assert(texture.Width == 260 and image.Source.Height == 400)
    elseif frame == 5 then
        group:Destroy()
        assert(not pcall(function() mesh.Visible = false end))
        viewport.Root:AddLocalPlayer()
    elseif frame == 9 then
        TestPicking()
    elseif frame == 10 then
        controller:SelectItem(assert(actor.Equipment:GetItem('Helmet')), {})
        controller:ApplySelection('Use')
    elseif frame == 13 then
        assert(not actor.Equipment:GetItem('Helmet'))
        assert(Services.InventoryService:Request('Open', FindCrate()))
    elseif frame == 16 then
        -- Ignore the initial AddItem events from the SERVER setup script.
        table.clear(acquired)
        TestTransfer()
    elseif frame == 19 then
        TestTakeAll()
    elseif frame == 22 then
        assert(not controller.Container and not controller.Windows.Root.Visible)
        assert(CountItems('ingred_bread_01') == 3)
        assert(#transfers == 1 and not transfers[1].Acquired and transfers[1].Items[1].Count == 1)
        assert(#acquired == 1 and acquired[1].Action == 'TakeAll')
        assert(acquired[1].Items[1].Record.RecordId == 'ingred_bread_01')
        assert(ItemSounds.GetPickupSound(acquired[1].Items[1].Record) == 'Item Ingredient Up')
        image:Destroy()
        viewport:Destroy()
        assert(not pcall(function() node.Visible = false end))
        controller.Requested = true
    elseif frame == 24 then
        controller.Control = true

        local bread = FindItem('ingred_bread_01')

        controller:SelectItem(bread, {})
        assert(controller.Selection and controller.Feedback.Icon.Visible)
        -- An independent CLIENT request invalidates a selection before pointer release.
        assert(Services.InventoryService:Request('Drop', bread, 1))
    elseif frame == 28 then
        assert(CountItems('ingred_bread_01') == 2)
        assert(#transfers == 2 and transfers[2].Action == 'Drop' and transfers[2].Items[1].Count == 1)
        assert(ItemSounds.GetDropSound(transfers[2].Items[1].Record) == 'Item Ingredient Down')
        assert(not controller.Selection and not controller.Feedback.Icon.Visible)
        -- Keep the centre of the view clear of all four inventory windows.
        controller.Windows.PlayerWindow.Root.Position = Numidium.UI.LayoutVector.new(0, 0, 0, 365)

        for _, panel in controller.Windows.Panels do
            panel.Window.Root.Position = Numidium.UI.LayoutVector.new(0, 0, 0, 365)
        end
    elseif frame == 30 then
        TestWorldHover()
        book = ClickWorldItem('bk_firmament', 153)
        assert(not controller.Feedback.Tooltip.Elapsed)
        assert(controller.Pending and not controller.Selection)
    elseif frame == 34 then
        assert(book.Parent == actor.Inventory and not dialogue.Prompt)
        assert(controller.Selection.Item == book and controller.Feedback.Icon.Visible)
        local _, x, y = ProjectWorldItem('bk_firmament', 193)

        controller:UpdateWorldHover(x, y)
        assert(not controller.Feedback.Item)
        controller:DropOnList(controller.Windows.Player)
        assert(not controller.Selection and book.Parent == actor.Inventory)

        breadStack = ClickWorldItem('ingred_bread_01', 153)
    elseif frame == 38 then
        assert(controller.Selection.Item == breadStack and controller.Selection.Count == 3)
        controller:OnKeyDown({ScanCodeName = 'Escape'})
        assert(not controller.Selection and breadStack.Parent == actor.Inventory)
        assert(not controller.Feedback.Icon.Visible and not controller.Quantity.Selection)

        breadStack = ClickWorldItem('ingred_bread_01', 193)
    elseif frame == 42 then
        assert(controller.Selection.Item == breadStack and controller.Selection.Count == 3)
        controller:DropInWorld(400, 10)
    elseif frame == 46 then
        assert(not controller.Selection and breadStack.Parent == actor.Parent and breadStack.Count == 3)
        book = ClickWorldItem('bk_firmament', 193)
        assert(controller.Pending)
        controller:Close()
    elseif frame == 50 then
        assert(book.Parent == actor.Inventory and not controller.Pending)
        assert(not controller.Selection and not controller.Feedback.Icon.Visible)
        assert(CountItems('bk_firmament') == 2)
        dialogue:Render({Title = 'Merchant', Text = 'Choose', Options = {'Yes', 'No'}, CanClose = false})
        assert(dialogue.Modal.Root.Visible and not dialogue.Close.Root.Visible)
        dialogue:Choose(0)
        assert(dialogue.Modal.Root.Visible)
    elseif frame == 54 then
        dialogue:Refresh()
        assert(not dialogue.Modal.Root.Visible)
        print('INVENTORY_UI_PASSED')
    end
end)
