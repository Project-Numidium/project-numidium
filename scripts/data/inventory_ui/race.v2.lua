local Services = Numidium.Services
local characters = assert(Services.MorrowindCharacterService)
local Dialogue = require('scripts.numidium-v2.morrowind.ui.dialogue')
local dialogue = Dialogue.new()
dialogue:Mount()

local darkElf

for _, race in ipairs(characters:GetRaces()) do
    if race.Id == 'dark elf' then
        darkElf = race
    end
end

assert(darkElf and #darkElf.SkillBonuses > 0 and #darkElf.Specials > 0)

local player = Services.PlayerService.LocalPlayer.Actor

if player:GetAttribute('Head') then
    local restored = characters:GetAppearance()
    assert(restored.Race == darkElf.Id and restored.Female)
    assert(restored.Head == player:GetAttribute('Head') and restored.Hair == player:GetAttribute('Hair'))
    print('RESUMED_WORLD')
    print('RACE_PASSED')
    return
end

local frames = 0
local headId
local hairId
local confirmed = false
local nameSubmitted = false

Services.RunService.PreRender:Connect(function()
    local page = Services.InteractionService:GetCurrent()

    if confirmed then
        if not page then
            local appearance = characters:GetAppearance()
            assert(appearance.Head == headId and appearance.Hair == hairId)
            assert(appearance.Female and appearance.Race == darkElf.Id)
            print('RACE_PASSED')
            confirmed = false
        end

        return
    end

    if not page then
        return
    end

    local dialog = assert(dialogue.Prompt)

    if page.Prompt == 'Name' then
        if not nameSubmitted then
            nameSubmitted = dialogue:Choose(1, 'Prisoner')
        end

        return
    end

    assert(page.Prompt == 'Race')
    frames += 1

    if frames == 5 then
        dialog:SelectRace(darkElf)
        if dialog.Female then
            dialog:ChangeSex()
        end

        assert(dialog.Rotation.Step == 0)
        dialog:SetRotation(.6)
    elseif frames == 10 then
        dialog:SetRotation(.615)
        dialog:UpdateRotation(1 / 60)
        assert(dialog.Angle > .6 and dialog.Angle < .615)
    elseif frames == 30 then
        assert(math.abs(dialog.Angle - .615) < .001)
        dialog:SetRotation(.99)
    elseif frames == 60 then
        dialog:SetRotation(.01)
        dialog:UpdateRotation(1 / 60)
        assert(dialog.Angle > .99 or dialog.Angle < .01)
    elseif frames == 75 then
        dialog:SetRotation(.6)
    elseif frames == 100 then
        local image = dialog.Modal.Root:FindFirstDescendantByName('HeadPreview')
        assert(image.AbsoluteSize.X > 200 and image.AbsoluteSize.Y > 200)

        dialog:SetRotation(.45)
        dialog:ChangeSex()

        local head, hair = dialog.Head, dialog.Hair

        dialog:ChangeFace(-1)
        dialog:ChangeHair(1)
        assert(dialog.Head ~= head and dialog.Hair ~= hair)
        headId, hairId = dialog.Head, dialog.Hair
    elseif frames > 100 and frames <= 140 then
        -- Rebuild the model during fast rotation, then return to the selected parts.
        local step = if frames % 2 == 0 then 1 else -1

        dialog:SetRotation((frames * .13) % 1)
        dialog:ChangeFace(step)
        dialog:ChangeHair(step)
    elseif frames == 150 then
        assert(dialog.Head == headId and dialog.Hair == hairId)
        dialog:Finish(2)
    elseif frames == 165 then
        assert(nameSubmitted and dialog.Head == headId and dialog.Hair == hairId and dialog.Female)
        dialog:Finish(1)
        confirmed = true
    end
end)
