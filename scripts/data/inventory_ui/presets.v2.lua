local Services = Numidium.Services
local Dialogue = require('scripts.numidium-v2.morrowind.ui.dialogue')
local dialogue = Dialogue.new()
dialogue:Mount()

local actor = Services.PlayerService.LocalPlayer.Actor
local frames = 0
local submitted = false

local function CheckSavedClass()
    assert(actor:GetAttribute('Class') == 'battlemage')
    assert(actor.Morrowind.ClassId == 'battlemage')
    print('PRESETS_PASSED')
end

if actor:GetAttribute('Class') == 'battlemage' then
    CheckSavedClass()
    print('RESUMED_WORLD')
    return
end

local function CheckPreview(picker, id, specialization, attributes, skills)
    local stats = picker.Stats
    local selected = picker.Classes[picker.List.Selected]

    assert(selected.Id == id and picker.List.Rows[picker.List.Selected].Selected)
    assert(picker.List.Artwork.Source == 'textures/levelup/' .. id .. '.dds')
    assert(stats.Specialization[1].Id == specialization)

    for index, attribute in ipairs(attributes) do
        assert(stats.Attributes[index].Id == attribute)
    end

    for index, skill in ipairs(skills) do
        assert(stats.Skills[index].Id == skill)
    end
end

Services.RunService.PreRender:Connect(function()
    local page = Services.InteractionService:GetCurrent()

    if not page then
        if submitted then
            CheckSavedClass()
            submitted = false
        end

        return
    end

    local dialog = assert(dialogue.Prompt)

    if page.Prompt == 'Race' then
        dialog:Finish(1)
        return
    end

    assert(page.Prompt == 'Class')
    frames += 1
    local picker = dialog.Presets

    if frames == 16 then
        dialog.PresetsButton:FireActivated({})
    elseif frames == 26 then
        CheckPreview(picker, 'acrobat', 'stealth', {'Agility', 'Endurance'}, {
            'Acrobatics', 'Athletics', 'Marksman', 'Sneak', 'Unarmored',
            'Speechcraft', 'Alteration', 'Spear', 'HandToHand', 'LightArmor',
        })
    elseif frames == 58 then
        picker.List.Rows[7]:FireActivated({Clicks = 1})
    elseif frames == 65 then
        CheckPreview(picker, 'battlemage', 'magic', {'Intelligence', 'Strength'}, {
            'Alteration', 'Destruction', 'Conjuration', 'Axe', 'HeavyArmor',
            'Mysticism', 'LongBlade', 'Marksman', 'Enchant', 'Alchemy',
        })
        assert(actor:GetAttribute('Class') ~= 'battlemage')
    elseif frames == 100 then
        picker.List:Navigate(7, 'Down')
    elseif frames == 106 then
        local _, offset = picker.List.Scroll.GetPosition()
        assert(picker.List.Selected == 8 and offset > 0)
        picker.List:Navigate(8, 'dpup')
    elseif frames == 112 then
        assert(picker.List.Selected == 7)
        picker.List.Rows[#picker.List.Rows]:FireActivated({Clicks = 1})
        assert(picker.Classes[picker.List.Selected].Id == 'test_scout')
        assert(picker.List.Artwork.Source == 'textures/levelup/warrior.dds')
        assert(picker.Stats.Skills[1].Id == 'Block' and picker.Stats.Skills[6].Id == 'LongBlade')
    elseif frames == 118 then
        picker.List.Rows[7]:FireActivated({Clicks = 1})
        picker.BackButton:FireActivated({})
    elseif frames == 124 then
        assert(dialog.Menu.Modal.Root.Visible and Services.UIService:IsInputCaptured())
        dialog.PresetsButton:FireActivated({})
    elseif frames == 130 then
        assert(picker.List.Selected == 7)
        picker.OkButton:FireActivated({})
        submitted = true
    end
end)
