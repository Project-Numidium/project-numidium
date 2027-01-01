local Services = Numidium.Services
local PhysicsService = Services.PhysicsService
local RenderService = Services.RenderService
local Ray = Numidium.Ray
local placementOptions = table.freeze({ Visual = true, IgnoreActors = true })
local pickupOptions = table.freeze({ Visual = true, IgnoreActors = false })
local InventoryService = Services.InventoryService
local InventoryViewService = Numidium.MorrowindServices.InventoryViewService
local UserInputService = Services.UserInputService
local UIService = Services.UIService
local Placement = require('scripts.numidium-v2.morrowind.placement')
local Equipment = require('scripts.numidium-v2.morrowind.equipment')
local Cursors = require('scripts.numidium-v2.morrowind.ui.components.cursors')
local ItemSounds = require('scripts.numidium-v2.morrowind.item_sounds')
local Controls = require('scripts.numidium-v2.morrowind.ui.inventory.controls')
local Feedback = require('scripts.numidium-v2.morrowind.ui.inventory.feedback')
local Quantity = require('scripts.numidium-v2.morrowind.ui.inventory.quantity')
local Windows = require('scripts.numidium-v2.morrowind.ui.inventory.windows')

local InventoryController = {}
InventoryController.__index = InventoryController

local function IsCurrent(selection)
    local item = selection.Item

    return item.IsValid and item.Revision == selection.Revision and item.Parent == selection.Inventory
end

function InventoryController.new(mapController, panels)
    local self = setmetatable({}, InventoryController)

    self.Windows = Windows.new(mapController, panels)
    self.Panels = panels or self.Windows.Root
    self.Feedback = Feedback.new()
    self.Quantity = Quantity.new()
    self.Player = assert(Services.PlayerService.LocalPlayer)

    return self
end

function InventoryController:Mount()
    local windows = self.Windows

    self:ConnectList(windows.Player)
    self:ConnectList(windows.Container)

    windows.Doll.Activated.Event:Connect(function(item) self:OnDollActivated(item) end)
    windows.Doll.Highlighted.Event:Connect(function(item) self:ShowTooltip(item) end)
    windows.TakeAll.Activated:Connect(function() self:Request('TakeAll', self.Container) end)
    windows.Close.Activated:Connect(function() self:Close() end)

    self.Quantity.Confirmed.Event:Connect(function(selection)
        if IsCurrent(selection) then
            self:Hold(selection)
        end
    end)

    InventoryService.Opened:Connect(function(inventory) self:OpenContainer(inventory) end)
    InventoryService.TransactionCommitted:Connect(function(event)
        local pending = self.Pending
        local matches = pending and pending.Sequence == event.Sequence

        if matches and pending.Take and event.Acquired then
            pending.Take.Item = event.Items[1].Item
        end

        ItemSounds.OnTransaction(event, matches and not pending.Take and pending.Dragging)
    end)
    InventoryService.Resolved:Connect(function(result) self:OnResolved(result) end)
    UserInputService.KeyDown:Connect(function(event) self:OnKeyDown(event) end)
    UserInputService.KeyUp:Connect(function(event)
        self.Shift = event.Shift
        self.Control = event.Control
    end)
    UserInputService.GamepadButtonDown:Connect(function(event) self:OnGamepadButton(event) end)
    UserInputService.FocusLost:Connect(function()
        self.Shift, self.Control = false, false
        self.PressShift, self.PressControl = false, false
        self:CancelSelection()
    end)
    UserInputService.PointerLeft:Connect(function() self.PointerOutside = true end)
    UserInputService.PointerEntered:Connect(function() self.PointerOutside = false end)
    UserInputService.PointerDown:Connect(function(event)
        -- MyGUI raises the pressed window even when the pointer hasn't moved.
        if self.Feedback.Icon.Visible or self.Feedback.Tooltip.Root.Visible then
            self.Feedback.Layer:BringToFront()
        end

        if event.ButtonName == 'Left' then
            -- A modifier may be released before the button activates on pointer up.
            self.PressShift = self.Shift
            self.PressControl = self.Control
        end

        if event.ButtonName == 'Right' and self.Capture then
            self:CancelOrClose()
        elseif event.ButtonName == 'Left' and self.Selection then
            self:DropInWorld(UIService:GetPointerPosition())
        elseif event.ButtonName == 'Left' and windows.Root.Visible and windows.Root.Enabled then
            self:PickupInWorld(UIService:GetPointerPosition())
        end
    end)

    Services.RunService.PreRender:Connect(function(dt) self:Update(dt) end)
    Services.RunService.Stopping:Connect(function() self:Hide() end)

    local function OnInteraction()
        local page = Numidium.MorrowindServices.InteractionService:GetCurrent()
        self.UsingTool = page and (page.Data.Alchemy == true or page.Data.Repair or page.Data.SoulChoice
            or page.Data.SelfEnchant or page.Data.Recharge)
    end

    self.Player:GetPropertyChangedSignal('Interaction'):Connect(OnInteraction)
    OnInteraction()
    InventoryViewService:Enable()
end

function InventoryController:ConnectList(list)
    list.Highlighted.Event:Connect(function(item, active, anchor)
        if active then
            self:ShowTooltip(item, anchor)
        elseif self.Feedback.Item == item then
            self:ShowTooltip(nil)
        end
    end)

    list.Activated.Event:Connect(function(item, event)
        local selection = self.Selection
        local control = self.Control or (event.ButtonName == 'Left' and self.PressControl)

        if not selection then
            self:SelectItem(item, event)
        elseif control and item and item == selection.Source and item.IsValid and item.Parent == self.Container then
            local take = self.Pending and self.Pending.Take

            if take and not take.Drop and take.Count + take.Queued < take.Available then
                -- Coalesce rapid clicks until we have the server's new revision.
                take.Queued += 1
                self.Feedback:Drag(take.Icon, take.Carried + take.Count + take.Queued)
            elseif not self.Pending and IsCurrent(selection) then
                self:Take(selection, item, 1)
            end
        elseif control and selection.Item == item and list == self.Windows.Player then
            if not self.Pending and IsCurrent(selection) and selection.Count < item.Count then
                selection.Count += 1
                self:Hold(selection)
            end
        else
            self:DropOnList(list)
        end
    end)

    list.Dragged.Event:Connect(function(item, event, finished)
        if finished then
            self:DropAt(event.UiX, event.UiY)
        elseif not self.Selection then
            self:SelectItem(item, event)
        end
    end)

    list.Scroll.Content.PointerUp:Connect(function(event)
        if event.ButtonName == 'Left' then
            self:DropOnList(list)
        end
    end)

    list.Scroll.Content.TouchTap:Connect(function() self:DropOnList(list) end)
end

function InventoryController:OpenContainer(inventory)
    local actor = self.Player.Actor

    if not actor or not inventory.IsValid or not inventory.IsResolved or inventory == actor.Inventory then
        return
    end

    self:CancelSelection()
    self.Container = inventory
    self.Windows.Container.Scroll.SetPosition(0, 0)

    self.Windows.ContainerWindow.Heading.Text = inventory.Parent.Name
end

function InventoryController:ShowTooltip(item, anchor)
    if item and item.IsValid and not self.Selection and not self.Quantity.Selection then
        self.Feedback:ShowItem(item, anchor)
    else
        self.Feedback:ShowItem(nil)
    end
end

local function CreateSelection(item)
    return {Item = item, Revision = item.Revision, Inventory = item.Parent, Count = item.Count}
end

function InventoryController:OnDollActivated(item)
    if self.Pending and self.Pending.Take then
        self.Pending.Take.Drop = self.Windows.Doll
        return
    end

    if self.Pending or self.Quantity.Selection then
        return
    end

    if self.Selection then
        self:ApplySelection('Use')
    elseif item and item.IsValid and item.EquippedSlot then
        local selection = CreateSelection(item)
        self:Hold(selection)
        self:Request('Unequip', item, item.Count, nil, item.EquippedSlot, selection)
    end
end

function InventoryController:SelectItem(item, event)
    if self.Pending or self.Quantity.Selection or not item or not item.IsValid then
        return
    end

    local selection = CreateSelection(item)
    local pointer = event.ButtonName == 'Left'
    local control = self.Control or (pointer and self.PressControl)
    local shift = self.Shift or (pointer and self.PressShift)

    if item.Count > 1 and not shift and not control then
        self:ShowTooltip(nil)
        self.Quantity:Open(selection)
    else
        selection.Count = if control then 1 else item.Count
        self:Hold(selection)
    end
end

function InventoryController:Hold(selection)
    if selection.Inventory == self.Container then
        self:Take(selection, selection.Item, selection.Count)
    else
        ItemSounds.PlayPickup(selection.Item.Record)
        self:StartDrag(selection)
    end
end

function InventoryController:Take(selection, source, count, drop)
    local inventory = self.Player.Actor.Inventory
    local carried = if selection.Inventory == inventory then selection.Count else 0

    self:Request('Transfer', source, count, inventory)

    if not self.Pending then
        return
    end

    local icon = self.Windows.Player:GetInfo(source).Icon
    selection.Source = source
    self.Selection = selection
    self.Pending.Take = {
        Selection = selection,
        Container = self.Container,
        Carried = carried,
        Count = count,
        Queued = 0,
        Available = source.Count,
        Revision = source.Revision,
        Icon = icon,
        Drop = drop,
    }

    self.Feedback:Drag(icon, carried + count)
end

function InventoryController:FinishTake(take, applied)
    local actor = self.Player.Actor
    local item = take.Item
    local source = take.Selection.Source
    local remaining = source.IsValid and source.Parent == take.Container
    local more = applied and take.Queued > 0 and remaining and source.Revision == take.Revision + 1
        and source.Count >= take.Queued

    if self.Selection ~= take.Selection then
        -- Cancelling releases the cursor, not the takes already requested by Ctrl-click.
        if more and actor and (self.Container == take.Container or take.Close) then
            self:Request('Transfer', source, take.Queued, actor.Inventory)
        end

        if take.Close and not self.Container then
            InventoryService:Request('Close')
        end

        return
    end

    if not applied or not actor or not item or not item.IsValid or item.Parent ~= actor.Inventory then
        self:CancelSelection()

        if not applied then
            self.Feedback:ShowError()
        end

        return
    end

    -- A transfer can split the source, move it intact, or add units to an existing stack.
    -- Only previously carried units of this same stack belong on the cursor.
    local selection = CreateSelection(item)
    selection.Count = take.Count

    if item == take.Selection.Item then
        selection.Count += take.Carried
    end

    if item.Count < selection.Count then
        self:CancelSelection()
        return
    end

    selection.Source = if remaining then source else nil
    self:StartDrag(selection)

    if more then
        self:Take(selection, source, take.Queued, take.Drop)
    elseif take.Drop == self.Windows.Doll then
        self:OnDollActivated(nil)
    elseif take.Drop then
        self:DropOnList(take.Drop)
    end
end

function InventoryController:StartDrag(selection)
    self.Selection = selection
    selection.Dragging = true

    self.Windows.Player:SetCarried(selection.Item, selection.Count)
    self.Feedback:Drag(self.Windows.Player:GetInfo(selection.Item).Icon, selection.Count)
end

function InventoryController:CancelSelection()
    -- An in-flight pickup still belongs to the player if the UI closes before the reply.
    if self.Pending and self.Pending.Action == 'Pickup' then
        self.Pending.Pickup = nil
    end

    self:SetPlacementCursor(false)
    self.Quantity:Cancel()
    self.Selection = nil
    self.Windows.Player:SetCarried(nil)
    self.Feedback:Drag(nil)
end

function InventoryController:DropOnList(list)
    if not self.Selection or not list.Inventory then
        return
    end

    if self.Pending and self.Pending.Take then
        self.Pending.Take.Drop = list
    elseif list.Inventory ~= self.Selection.Inventory then
        self:ApplySelection('Transfer', list.Inventory)
    elseif self.Selection.Item.IsValid and self.Selection.Item.EquippedSlot and not self.Pending then
        self:ApplySelection('Unequip')
    else
        if self.Selection.Item.IsValid and (not self.Pending or self.Pending.Carry == self.Selection) then
            ItemSounds.PlayDrop(self.Selection.Item.Record)
        end

        self:CancelSelection()
    end
end

function InventoryController:DropAt(x, y)
    local windows = self.Windows

    if self.Container and Controls.Contains(windows.Container.Root, x, y) then
        self:DropOnList(windows.Container)
    elseif Controls.Contains(windows.Doll.Root, x, y) then
        self:OnDollActivated(nil)
    elseif Controls.Contains(windows.Player.Root, x, y) then
        self:DropOnList(windows.Player)
    else
        self:DropInWorld(x, y)
    end
end

function InventoryController:TraceWorld(x, y, options)
    local windows = self.Windows

    if self.Pending or self.Quantity.Selection or not windows.Root.Visible or not windows.Root.Enabled
        or Numidium.MorrowindServices.InteractionService:GetCurrent() then
        return false
    end

    local width, height = Numidium.UI.GetViewportSize()

    if x < 0 or y < 0 or x >= width or y >= height or UIService:IsPointOverUI(x, y)
        or Controls.Contains(windows.PlayerWindow.Root, x, y)
        or (self.Container and Controls.Contains(windows.ContainerWindow.Root, x, y)) then
        return false
    end

    local u, v = x / width, y / height
    local origin = RenderService:WorldPointFromViewport(u, v)

    if not origin then
        return false
    end

    -- Cast far enough to cover the actor's reach even in third person. Camera depth
    -- alone would extend reach towards the corners of the viewport.
    local actor = self.Player.Actor
    local eyes = Placement.GetOrigin(actor, Numidium.Vector3)
    local reach = InventoryService:GetItemReach(actor)
    local depth = reach + (origin - eyes).Magnitude
    local destination = RenderService:WorldPointFromViewport(u, v, depth)

    if not destination or origin == destination then
        return false
    end

    local hit = PhysicsService:Raycast(Ray.new(origin, destination - origin), options)

    if hit and (hit.Position - eyes).Magnitude <= reach then
        return true, hit
    end

    -- A valid world click beyond reach still drops the item at the actor's feet.
    return true, nil
end

function InventoryController:GetPickupTarget(x, y)
    if self.Selection or not self.Windows.PlayerWindow.Root.Visible or not self.Player.IsValid then
        return nil
    end

    local actor = self.Player.Actor

    if not actor or not actor.Inventory then
        return nil
    end

    local _, hit = self:TraceWorld(x, y, pickupOptions)
    local item = hit and hit.Object

    if not item or not item:IsA('Item') or not item.Parent or not item.Parent:IsA('Cell') then
        return nil
    end

    return item, hit.Position
end

function InventoryController:UpdateWorldHover(x, y)
    local feedback = self.Feedback

    if feedback.ErrorTime then
        return
    end

    local item = self:GetPickupTarget(x, y)

    if item and item.Name ~= '' and not item:GetAttribute('Disabled') then
        if item ~= feedback.Item then
            feedback:ShowItem(item)
        end
    elseif feedback.InWorld then
        feedback:ShowItem(nil)
    end
end

function InventoryController:PickupInWorld(x, y)
    local item, point = self:GetPickupTarget(x, y)

    if item then
        self:ShowTooltip(nil)
        self:Request('Pickup', item, item.Count, self.Player.Actor.Inventory, nil, nil, point)
    end
end

function InventoryController:GetDropTarget(x, y)
    if not self.Selection or self.Selection.Inventory ~= self.Player.Actor.Inventory then
        return false
    end

    local overWorld, hit = self:TraceWorld(x, y, placementOptions)

    return overWorld, if Placement.IsSurface(hit) then hit.Position else nil
end

function InventoryController:SetPlacementCursor(active)
    if active and not self.PlacementCursor and Cursors.DropGround then
        self.PreviousCursor = Services.CursorService.DefaultCursor
        self.PlacementCursor = true
        Services.CursorService.DefaultCursor = Cursors.DropGround
    elseif not active and self.PlacementCursor then
        Services.CursorService.DefaultCursor = self.PreviousCursor
        self.PreviousCursor = nil
        self.PlacementCursor = false
    end
end

function InventoryController:DropInWorld(x, y)
    local overWorld, point = self:GetDropTarget(x, y)

    if overWorld then
        self:SetPlacementCursor(false)
        self:ApplySelection('Drop', nil, point)
    end
end

function InventoryController:ApplySelection(action, destination, point)
    local selection = self.Selection

    if not selection or not IsCurrent(selection) or self.Pending then
        self:CancelSelection()
        return
    end

    local item = selection.Item
    local slot = item.EquippedSlot
    local count = selection.Count

    if action == 'Use' then
        if slot then
            action = 'Unequip'
        else
            local info = self.Windows.Player:GetInfo(item)

            slot = Equipment.PreferredSlot(self.Player.Actor.Equipment, info.Slots)
            count = if slot then item.Count else 1
        end
    end

    self:Request(action, item, count, destination, slot, nil, point)
end

function InventoryController:Request(action, item, count, destination, slot, carry, point)
    if self.Pending or not item or not item.IsValid or (destination and not destination.IsValid) then
        return
    end

    local sequence = InventoryService:Request(action, item, count, destination, slot, point)

    if sequence then
        self.Pending = {
            Sequence = sequence,
            Action = action,
            Container = self.Container,
            Carry = carry,
            Pickup = if action == 'Pickup' then item else nil,
            Dragging = self.Selection and self.Selection.Item == item and self.Selection.Dragging
                and (action ~= 'Unequip' or carry ~= nil),
        }
    else
        self:CancelSelection()
        self.Feedback:ShowError()
    end
end

function InventoryController:OnResolved(result)
    local pending = self.Pending

    if not pending or pending.Sequence ~= result.Sequence then
        return
    end

    self.Pending = nil

    if pending.Take then
        self:FinishTake(pending.Take, result.Applied)
        return
    end

    if pending.Action == 'Pickup' then
        local item = pending.Pickup
        local actor = self.Player.Actor

        if not item or not actor or not self.Windows.Root.Visible or not self.Windows.Root.Enabled
            or not self.Windows.PlayerWindow.Root.Visible or Numidium.MorrowindServices.InteractionService:GetCurrent() then
            return
        end

        if result.Applied and item.IsValid and item.Parent == actor.Inventory then
            -- TransactionCommitted already played the pickup sound. Use the new stack revision.
            self:StartDrag(CreateSelection(item))
        elseif not result.Applied then
            self.Feedback:ShowError()
        end

        return
    end

    -- A player can put the item down before the unequip reply arrives.
    local carry = pending.Carry

    if result.Applied and carry and self.Selection == carry then
        local item = carry.Item

        if item.IsValid and item.Parent == carry.Inventory and not item.EquippedSlot
            and item.Count == carry.Count and item.Revision == carry.Revision + 1 then
            carry.Revision = item.Revision
            return
        end
    end

    self:CancelSelection()

    if not result.Applied and self.Windows.Root.Visible then
        self.Feedback:ShowError()
    elseif pending.Action == 'TakeAll' and pending.Container == self.Container then
        self:Close()
    end
end

function InventoryController:CancelOrClose()
    for _, panel in self.Windows.Panels do
        if panel.Editor and panel.Editor.Close() then
            return
        end

        if panel.Confirmation and panel.Confirmation:Close() then
            return
        end
    end

    if self.Selection or self.Quantity.Selection then
        self:CancelSelection()
    else
        self:Close()
    end
end

function InventoryController:OnKeyDown(event)
    self.Shift = event.Shift
    self.Control = event.Control

    if event.IsRepeat or not self.Windows.Root.Visible or not self.Windows.Root.Enabled
        or Numidium.MorrowindServices.InteractionService:GetCurrent() then
        return
    end

    if event.ScanCodeName == 'Escape' then
        self:CancelOrClose()
    elseif self.Quantity.Selection then
        if event.ScanCodeName == 'Return' and Services.UIService:GetFocusedWidget() == self.Quantity.Slider.Root then
            self.Quantity:Accept()
        end
    elseif event.ScanCodeName == 'Delete' and self.Selection and self.Selection.Inventory == self.Player.Actor.Inventory then
        self:ApplySelection('Drop')
    end
end

function InventoryController:OnGamepadButton(event)
    if not self.Windows.Root.Visible or not self.Windows.Root.Enabled or Numidium.MorrowindServices.InteractionService:GetCurrent() then
        return
    end

    if event.ButtonName == 'b' then
        self:CancelOrClose()
    elseif self.Quantity.Selection then
        if event.ButtonName == 'a' and Services.UIService:GetFocusedWidget() == self.Quantity.Slider.Root then
            self.Quantity:Accept()
        end
    elseif event.ButtonName == 'x' and self.Selection and self.Selection.Inventory == self.Player.Actor.Inventory then
        self:OnDollActivated(nil)
    elseif event.ButtonName == 'leftshoulder' or event.ButtonName == 'rightshoulder' then
        if not self.Container then
            self.Windows:CyclePanel(if event.ButtonName == 'rightshoulder' then 1 else -1)
            return
        end

        local useContainer = self.Container and event.ButtonName == 'rightshoulder'
        local list = if useContainer then self.Windows.Container else self.Windows.Player

        list:FocusFirst()
    elseif event.ButtonName == 'dpdown' and not Services.UIService:GetFocusedWidget() then
        self.Windows.Player:FocusFirst()
    elseif event.ButtonName == 'y' and self.Container then
        self:Request('TakeAll', self.Container)
    end
end

function InventoryController:Hide()
    for _, panel in self.Windows.Panels do
        panel.Tooltip:Hide()

        if panel.Editor then
            panel.Editor.Close()
        elseif panel.Confirmation then
            panel.Confirmation:Close()
        end
    end

    self:CancelSelection()
    self.WasInteractive = false
    self.Windows.Root.Visible = false
    self.Windows.Doll:Release()

    if self.Capture then
        self.Capture:Release()
        self.Capture = nil
    end
end

function InventoryController:Close()
    if self.Container then
        local take = self.Pending and self.Pending.Take

        if take and take.Container == self.Container and take.Queued > 0 then
            -- Keep the final transfer ahead of Close on the ordered request queue.
            take.Close = true
        else
            InventoryService:Request('Close')
        end

        self.Container = nil
    end

    self.Requested = false
    self:Hide()
    InventoryViewService:Close()
end

function InventoryController:Update(dt)
    local mode = InventoryViewService:GetMode()
    local actor = if self.Player.IsValid then self.Player.Actor else nil
    local windows = self.Windows

    if mode == 'Disabled' then
        if windows.Root.Visible or self.Container or self.Requested then
            self:Close()
        end

        return
    end

    if mode == 'Requested' then
        self.Requested = true
    end

    if self.Container and (not self.Container.IsValid or not self.Container.IsResolved) then
        self.Container = nil
        self:Hide()
    end

    local interactive = mode == 'Inventory' or self.Requested or self.Container ~= nil
    local pinned = mode == 'None' and windows:HasPinnedPanel()

    if self.UsingTool or mode == 'Blocked' or not actor or not actor.Inventory or not actor.Equipment or not (interactive or pinned) then
        if windows.Root.Visible then
            self:Hide()
        end

        return
    end

    local selection = self.Selection or self.Quantity.Selection

    -- The updated stack can arrive one frame before its request is acknowledged.
    local awaitingUpdate = self.Pending and (self.Pending.Carry == selection or self.Pending.Take)

    if selection and not awaitingUpdate and not IsCurrent(selection) then
        self:CancelSelection()
    end

    if not interactive and windows.Root.Enabled then
        self:CancelSelection()
    end

    windows.Root.Visible = true
    windows.Root.Enabled = interactive
    windows:Update(actor, self.Container, dt)

    if interactive and mode ~= 'Inventory' and not self.Capture then
        -- Include HUD shortcuts when browsing inventory, but keep container input isolated.
        local root = if self.Container then windows.Root else self.Panels
        self.Capture = Services.UIService:CaptureInput(root, {Pause = true})
    end

    if self.Capture and not self.WasInteractive
        and UserInputService:GetLastInputDevice() == Numidium.Enum.InputDevice.Controller then
        local list = if self.Container then windows.Container else windows.Player

        list:FocusFirst()
    end

    self.WasInteractive = interactive

    if self.Selection then
        local _, point = self:GetDropTarget(UIService:GetPointerPosition())
        self:SetPlacementCursor(point ~= nil)
    elseif interactive and not self.PointerOutside and UserInputService:IsWindowFocused()
        and UserInputService:GetLastInputDevice() ~= Numidium.Enum.InputDevice.Controller then
        self:UpdateWorldHover(UIService:GetPointerPosition())
    elseif self.Feedback.InWorld then
        self:ShowTooltip(nil)
    end

    self.Feedback:Update(dt)
end

return table.freeze({new = InventoryController.new})
