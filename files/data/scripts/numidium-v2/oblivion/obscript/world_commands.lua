return function(context, Register, Placement)
    local function SetLinkedPoints(ref, enabled)
        if context.Navigation:SetLinkedPathPointsEnabled(ref.Object, enabled) then
            context.Pages:Set('World', nil, 'OBLinkedPoints', ref.Id, enabled)
        else
            context:Warn('unresolved linked path points for ' .. ref.Id)
        end
    end

    Placement('EnableLinkedPathPoints', function(ref) SetLinkedPoints(ref, true) end)
    Placement('DisableLinkedPathPoints', function(ref) SetLinkedPoints(ref, false) end)
    Placement('Unlock', function(ref)
        ObjectFields.Write(ref.Object, ObjectFields.Lock.Locked, false)
        ObjectFields.Write(ref.Object, ObjectFields.Lock.LockLevel, 0)
    end)
    Register('Activate', function(owner)
        if context.ActionTarget and owner.Form == context.ActionTarget.Form then
            context.DefaultAction = true
        end
    end)
    local function SetEnabled(owner, enabled)
        if owner.Form == 0x14 and context.Player then
            ObjectFields.Write(context.Player, ObjectFields.Reference.IsDisabled, if enabled then nil else true)
            return
        end

        if not context.ReferenceService:SetEnabled(tostring(owner.Form), enabled, context.Player) then
            local command = if enabled then 'Enable' else 'Disable'
            context:Warn('unresolved or parent-controlled reference ' .. owner.Id .. ' for ' .. command)
        end
    end

    Register('Enable', function(owner) SetEnabled(owner, true) end)
    Register('Disable', function(owner) SetEnabled(owner, false) end)
    Placement('MoveTo', function(ref, target)
        local object = ref.Object
        local cell = object.Parent.Id:sub(6)
        local position, yaw = context.Simulation:GetMarkerPlacement(cell, target.Id)
        position = position or context:Position(target)
        if not position then
            context:Warn('unresolved MoveTo destination ' .. target.Id)
            return
        end
        -- Spawn preparation may already have placed the actor at the marker.
        -- Avoid an extra travel revision for the rounded network pose.
        if (object.Position - position).Magnitude < 1 then
            return
        end
        if ref.Form == 0x14 then
            for _, player in context.Players:GetPlayers() do
                if player.Actor == object then
                    context.Simulation:TeleportPlayer(player, cell, position, yaw)
                    return
                end
            end
        else
            context.Simulation:RelocateActor(object, position)
        end
    end)

    Placement('SetOpenState', function(ref, state) ref.Object.IsOpen = state ~= 0 end)
    Placement('Lock', function(ref, level)
        ObjectFields.Write(ref.Object, ObjectFields.Lock.Locked, true)
        ObjectFields.Write(ref.Object, ObjectFields.Lock.LockLevel, level or 0)
    end)
    Placement('PlayGroup', function(ref, group)
        if (group == 3 or group == 4) and ref.Object:IsA('Activator') then
            if not ref.Object.IsMoving then
                ref.Object.IsOpen = group == 3
            end
        else
            context:Warn('unsupported PlayGroup animation ' .. tostring(group))
        end
    end)
end
