local Services = Numidium.Services
local Dialogue = require('scripts.numidium-v2.morrowind.ui.dialogue')
local dialogue = Dialogue.new()
dialogue:Mount()

local actor = Services.PlayerService.LocalPlayer.Actor
local tower = "beggar's nose"
local shadow = 'moonshadow sign'
local frames = 0
local submitted = false
local editingClass = false

if actor:GetAttribute('BirthSign') == tower then
    print('BIRTHSIGN_PASSED')
    print('RESUMED_WORLD')
    return
end

local function CheckPreview(dialog, id, art, descriptions)
    local list = dialog.List
    local sign = dialog.Signs[list.Selected]
    local rows = dialog.Spells:FindAllChildrenByName('SpellEffect')

    assert(sign.Id == id and list.Rows[list.Selected].Selected)
    assert(list.Artwork.Source == sign.Texture and string.find(sign.Texture, art, 1, true))
    assert(Services.VFSService.FileExists(sign.Texture))
    assert(#rows == #descriptions)

    for index, row in ipairs(rows) do
        local icon = row:FindFirstChildByName('Icon')
        local label = row:FindFirstChildByName('Description')

        assert(Services.VFSService.FileExists(icon.Source))
        assert(label.Text == descriptions[index], label.Text)
        assert(row.AbsoluteSize.Y == 24 and icon.AbsoluteSize.X == 16 and label.AbsoluteSize.X > 300)
    end
end

local function CheckAllSigns(dialog)
    assert(#dialog.Signs == 13)

    for index, sign in ipairs(dialog.Signs) do
        dialog.List:Select(index)
        assert(dialog.List.Artwork.Source == sign.Texture and Services.VFSService.FileExists(sign.Texture))

        local icons = dialog.Spells:FindAllDescendantsByName('Icon')
        local count = 0

        for _, spell in ipairs(sign.Spells) do
            count += #spell.Effects
        end

        assert(count > 0 and #icons == count)

        for _, icon in ipairs(icons) do
            assert(Services.VFSService.FileExists(icon.Source))
        end
    end
end

Services.RunService.PreRender:Connect(function()
    local page = Services.InteractionService:GetCurrent()

    if not page then
        if submitted then
            assert(actor:GetAttribute('BirthSign') == tower)
            print('BIRTHSIGN_PASSED')
            submitted = false
        end

        return
    end

    local dialog = assert(dialogue.Prompt)

    if page.Prompt == 'Class' then
        if not editingClass then
            assert(actor:GetAttribute('BirthSign') == shadow)
            dialog.PresetsButton:FireActivated({})
            dialog.Presets.OkButton:FireActivated({})
            editingClass = true
        end

        return
    end

    assert(page.Prompt == 'BirthSign')
    frames += 1

    if frames == 12 then
        CheckPreview(dialog, 'elfborn', 'tx_birth_apprent', {
            'Fortify Maximum Magicka 1.5x INT', 'Weakness to Magicka 50%',
        })
    elseif frames == 57 then
        dialog.List.Rows[12]:FireActivated({Clicks = 1})
    elseif frames == 68 then
        CheckPreview(dialog, tower, 'tx_birth_tower', {
            'Open 50 pts on Touch', 'Detect Animal 200 ft for 60 secs on Self',
            'Detect Enchantment 200 ft for 60 secs on Self', 'Detect Key 200 ft for 60 secs on Self',
        })
        local _, offset = dialog.List.Scroll.GetPosition()
        assert(offset > 0)
    elseif frames == 110 then
        dialog.List.Rows[9]:FireActivated({Clicks = 1})
    elseif frames == 120 then
        CheckPreview(dialog, shadow, 'tx_birth_shadow', {'Invisibility for 60 secs on Self'})
        assert(actor:GetAttribute('BirthSign') == nil)
    elseif frames == 150 then
        dialog.BackButton:FireActivated({})
    elseif frames == 162 then
        assert(editingClass and Services.UIService:IsInputCaptured())
        CheckPreview(dialog, shadow, 'tx_birth_shadow', {'Invisibility for 60 secs on Self'})
        CheckAllSigns(dialog)
        dialog.List.Rows[12]:FireActivated({Clicks = 2})
        submitted = true
    end
end)
