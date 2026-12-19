local Services = Numidium.Services
local Dialogue = require('scripts.numidium-v2.morrowind.ui.dialogue')
local dialogue = Dialogue.new()
dialogue:Mount()

local actor = Services.PlayerService.LocalPlayer.Actor
local name = 'Wayfarer'

if actor:GetAttribute('Class') == name then
    assert(actor:GetAttribute('Speed') == 40)
    print('RESUMED_WORLD')
    print('CLASS_PASSED')
    return
end

local function CheckTooltip(window, entry)
    local renderer = window.ClassTooltip
    local tooltip = renderer.Tooltip
    local root = tooltip.Root

    assert(root.Overlay and root.Parent == window.Modal.Root)
    renderer:Render(entry)
    tooltip:Show()
    tooltip:Update(0.05)
    assert(not root.Visible)
    tooltip:Update(0.06)
    assert(root.Visible)

    -- Exercise a half-pixel center away from the viewport edges.
    local size = root.Size
    root.Size = Numidium.UI.LayoutVector.new(0, 335, 0, 100)
    tooltip:Move(400, 300)
    assert(root.AbsolutePosition.X == 233 and root.AbsolutePosition.Y == 324)
    tooltip:Move(799, 599)
    assert(root.AbsolutePosition.X == 465 and root.AbsolutePosition.Y == 491)
    root.Size = size
    tooltip:FollowPointer()
end

local frames = 0
local confirmed = false

Services.RunService.PreRender:Connect(function()
    local page = Services.InteractionService:GetCurrent()

    if confirmed then
        if not page then
            assert(actor:GetAttribute('Class') == name and actor:GetAttribute('Speed') == 40)
            print('CLASS_PASSED')
            confirmed = false
        end

        return
    end

    if not page then
        return
    end

    local dialog = assert(dialogue.Prompt)

    if page.Prompt == 'Race' then
        dialog:Finish(1)
        return
    end

    assert(page.Prompt == 'Class')
    frames += 1
    local form = dialog.Form

    if frames == 18 then
        dialog:ShowPresets()
    elseif frames == 22 then
        dialog:Back()
    elseif frames == 30 then
        dialog.CustomButton:FireActivated({})
    elseif frames == 45 then
        assert(form.Name.Text == 'Adventurer')
        assert(form.Stats.Skills[1].Id == 'Block' and form.Stats.Skills[10].Id == 'Enchant')
        CheckTooltip(form.Window, form.Stats.Attributes[1])
    elseif frames == 52 then
        CheckTooltip(form.Window, form.Stats.Skills[1])
    elseif frames == 60 then
        CheckTooltip(form.Window, form.Stats.Skills[2])
    elseif frames == 75 then
        CheckTooltip(form.Window, form.Stats.Specialization[1])
    elseif frames == 90 then
        form:OpenPicker(form.Stats.Specialization, 1)
        assert(not form.Window.ClassTooltip.Root.Visible)
    elseif frames == 95 then
        CheckTooltip(form.Popup, form.Stats.Specializations[1])
    elseif frames == 105 then
        form:Select(form.Stats.Specialization, 1, form.Stats.Specializations[2])
        assert(Services.UIService:IsInputCaptured())
        form:OpenPicker(form.Stats.Attributes, 1)
    elseif frames == 120 then
        form:Select(form.Stats.Attributes, 1, form.Stats.Attributes[2])
        assert(Services.UIService:IsInputCaptured())
        assert(form.Stats.Attributes[2].Id == 'Strength')
        form:OpenPicker(form.Stats.Skills, 1)
    elseif frames == 140 then
        form:Select(form.Stats.Skills, 1, form.Stats.Skills[10])
        assert(Services.UIService:IsInputCaptured())
        assert(form.Stats.Skills[10].Id == 'Block' and form.Stats.Skills[1].Id == 'Enchant')
        form:EditDescription()
        form.Popup.Editor.Text = 'I travel by ship.\nI have no luggage.'
    elseif frames == 158 then
        assert(form.Popup.Editor.MultiLine)
        form.Popup.AcceptButton:FireActivated({})
        assert(Services.UIService:IsInputCaptured())
        assert(form.Description == 'I travel by ship.\nI have no luggage.')
        form:EditDescription()
        assert(form.Popup.Editor.Text == form.Description)
        form:Back()
        form:OpenPicker(form.Stats.Attributes, 2)

        for _, attribute in ipairs(form.Stats.AttributeOptions) do
            if attribute.Id == 'Speed' then
                form:Select(form.Stats.Attributes, 2, attribute)
            end
        end

        form.Name.Text = name
        form:Back()
    elseif frames == 165 then
        dialog.CustomButton:FireActivated({})
    elseif frames == 180 then
        assert(form.Name.Text == name and form.Stats.Specialization[1].Id == 'magic')
        form:Confirm()
        confirmed = true
    end
end)
