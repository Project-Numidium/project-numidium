local Services = Numidium.Services
local CharacterService = Services.MorrowindCharacterService
local Dialogue = require('scripts.numidium-v2.morrowind.ui.dialogue')
local MapController = require('scripts.numidium-v2.morrowind.map_controller')
local map = MapController.new()
local dialogue = Dialogue.new()
dialogue:Mount()

local actor = Services.PlayerService.LocalPlayer.Actor
local frames = 0
local step = 0
local lastPage
local submitted = false
local initialTime
local private = false

if actor:GetAttribute('BirthSign') == 'moonshadow sign' and actor:GetAttribute('Class') == 'bard' then
    local Windows = require('scripts.numidium-v2.morrowind.ui.inventory.windows')
    local windows = Windows.new(map)
    local stats, magic = windows.Panels[1], windows.Panels[2]

    stats:Update(actor)
    magic:Update(actor)

    assert(stats.Class.Text == 'Bard' and stats.Race.Text == 'Dark Elf')
    assert(stats.Values.Speechcraft.Field.Text == '35', stats.Values.Speechcraft.Field.Text)
    local renderer = stats.Tooltip
    renderer:Render(stats.ClassInfo)
    assert(renderer.Root:FindFirstDescendantByName('ClassSpecialization').Text == 'Specialization: Stealth')

    local level = stats:LevelTooltip()
    assert(level.LevelProgress == 0 and level.Threshold == 10)
    level.LevelProgress = 11
    renderer:Render(level)
    local progress = renderer.Root:FindFirstDescendantByName('LevelProgress')
    assert(progress.AbsoluteSize.X == 180 and progress.AbsoluteSize.Y == 20)
    assert(progress:FindFirstChildByName('LevelProgressText').Text == '11/10')

    local StatBar = require('scripts.numidium-v2.morrowind.ui.components.stat_bar')
    for _, stat in StatBar.Vitals do
        local bar = stats.Bars[stat.Id]
        renderer:Render({Vital = stat, Bar = bar})
        local text = renderer.Root:FindFirstDescendantByName('VitalDescription').Text
        assert(text == Services.L10NService:GetGameString(stat.Help, '') .. '\n' .. bar.Current .. ' / ' .. bar.Maximum)
    end

    assert(magic.Effects.Groups['Resist Fire'], 'Missing active racial ability')
    local resist = magic.Effects.Groups['Resist Fire']
    assert(resist.Icon and resist.Description, 'Missing active effect details')

    -- Notes are scoped to the active map cell, populated after the world UI starts.
    local ready
    ready = Services.RunService.PreRender:Connect(function()
        if not map.State then
            return
        end

        ready:Disconnect()
        for _, marker in Services.MapService:GetNotes() do
            if marker.Name == 'Review checkpoint' then
                print('RESUMED_WORLD')
                print('REVIEW_PASSED')
                return
            end
        end

        error('Map annotation did not survive a world resume')
    end)
    return
end

local function SelectRecord(picker, id)
    for index, record in ipairs(picker.Records) do
        if record.Id == id then
            picker:Select(index)
            return
        end
    end

    error('Missing record ' .. id)
end

local function CheckPreview(dialog)
    local data = dialog.Data
    local attributes = CharacterService:GetAttributes()

    assert(attributes[1].Id == 'Strength' and attributes[8].Id == 'Luck')
    assert(data.Name == 'Test Player' and data.Race == 'Dark Elf' and data.Class == 'Bard')
    assert(data.BirthSignId == 'moonshadow sign')
    assert(#data.MajorSkills == 5 and #data.MinorSkills == 5)
    assert(data.Health == 40 and data.Magicka == 50 and data.Fatigue == 150,
        data.Health .. '/' .. data.Magicka .. '/' .. data.Fatigue)
    assert(data.Values.Speechcraft == 35 and data.Values.Axe == 5)
    assert(dialog.Rows.AbsoluteSize.Y > dialog.Scroll.Root.AbsoluteSize.Y)
    assert(Services.SettingsService.Interface.TooltipDelay == 1)
    assert(Services.UIService:IsInputCaptured())
end

local function ShowSpell(dialog)
    local renderer = dialog.Window.ClassTooltip
    local tooltip = renderer.Tooltip
    local spell

    for _, entry in ipairs(dialog.Data.Spells) do
        if entry.Name == 'Ancestor Guardian' then
            spell = entry
        end
    end

    assert(spell and dialog.Rows:FindFirstChildByName(spell.Id))
    tooltip:Show()
    tooltip.Populate = function() renderer:Render(spell) end
    tooltip:Update(.9)
    assert(not tooltip.Root.Visible)
    tooltip:Update(.11)
    assert(tooltip.Root.Visible)
    assert(tooltip.Root:FindFirstDescendantByName('Description').Text == 'Sanctuary 50 pts for 60 secs on Self')
end

Services.RunService.PreRender:Connect(function()
    local page = Services.InteractionService:GetCurrent()

    if not page then
        if submitted then
            assert(not CharacterService:GetCharacterReview())
            local state = assert(Services.MapService:GetState())
            Services.MapService:SetNote(state.X, state.Y, 'Review checkpoint')
            print('REVIEW_PASSED')
            submitted = false
        end

        return
    end

    if page.Revision ~= lastPage then
        frames = 0
        lastPage = page.Revision
    end

    frames += 1
    local dialog = assert(dialogue.Prompt, 'Missing dialog for ' .. tostring(page.Prompt) .. ' at step ' .. step)

    if frames == 6 then
        if step == 0 then
            local pause = Services.TimeService:Pause()
            assert((pause ~= nil) == private)
            if pause then
                pause:Release()
            end
        end
        assert(Services.UIService:IsPaused() == private, page.Prompt)
    end

    if page.Prompt == 'Review' then
        if step < 4 and frames == 6 then
            step += 1
            local action = ({'Name', 'Race', 'Class', 'BirthSign'})[step]
            dialog.Buttons[action]:FireActivated({})
        elseif step == 4 then
            if frames == 6 then
                CheckPreview(dialog)
                initialTime = Services.TimeService:GetTime().SimulationSeconds
            elseif frames == 65 then
                local current = Services.TimeService:GetTime().SimulationSeconds
                assert(if private then current == initialTime else current > initialTime, 'Unexpected review clock')
                dialog.Scroll.SetPosition(0, 10000)
            elseif frames == 105 then
                ShowSpell(dialog)
            elseif frames == 155 then
                step = 5
                dialog.Buttons.Back:FireActivated({})
            end
        elseif step == 5 and frames == 6 then
            CheckPreview(dialog)
            step = 6
            dialog.Buttons.Class:FireActivated({})
        elseif step == 6 and frames == 6 then
            assert(dialog.Data.Class == 'Scholar' and dialog.Data.ClassDescription == 'Saved description')
            assert(dialog.Data.MajorSkills[1] == 'Block' and dialog.Data.MinorSkills[1] == 'LongBlade')
            local renderer = dialog.Window.ClassTooltip
            renderer:Render({Profile = true, Name = dialog.Data.Class, Description = dialog.Data.ClassDescription,
                Specialization = dialog.Data.Specialization})
            assert(renderer.Root:FindFirstDescendantByName('ClassSpecialization').Text == 'Specialization: Combat')
            step = 7
            dialog.Buttons.Class:FireActivated({})
        elseif step == 7 and frames == 6 then
            CheckPreview(dialog)
            step = 8
            dialog.Buttons.Race:FireActivated({})
        elseif step == 8 and frames == 6 then
            assert(dialog.Data.Class == 'Bard' and dialog.Data.Race == 'Nord')
            assert(dialog.Data.Health == 50 and dialog.Data.Values.Strength == 50)
            step = 9
            dialog.Buttons.Race:FireActivated({})
        elseif step == 9 and frames == 6 then
            CheckPreview(dialog)
            dialog.Buttons.OK:FireActivated({})
            submitted = true
        end
    elseif frames == 6 then
        if page.Prompt == 'Name' and step == 1 then
            dialogue:Choose(1, 'Test Player')
        elseif page.Prompt == 'Race' and (step == 2 or step == 8 or step == 9) then
            local race = if step == 8 then 'nord' else 'dark elf'
            dialog.RaceButtons[race]:FireActivated({Clicks = 1})
            if dialog.Female then
                dialog:ChangeSex()
            end
            dialog:Finish(1)
        elseif page.Prompt == 'Class' and step == 6 then
            dialog.CustomButton:FireActivated({})
            dialog.Form.Name.Text = 'Scholar'
            dialog.Form.Description = 'Saved description'
            dialog.Form:Confirm()
        elseif page.Prompt == 'Class' and step == 7 then
            dialog.CustomButton:FireActivated({})
            assert(dialog.Form.Name.Text == 'Scholar' and dialog.Form.Description == 'Saved description')
            assert(dialog.Form.Stats.Skills[1].Id == 'Block')
            dialog.Form:Back()
            dialog.PresetsButton:FireActivated({})
            SelectRecord(dialog.Presets.List, 'bard')
            dialog.Presets.OkButton:FireActivated({})
        elseif page.Prompt == 'Class' and step == 3 then
            dialog.PresetsButton:FireActivated({})
            SelectRecord(dialog.Presets.List, 'bard')
            dialog.Presets.OkButton:FireActivated({})
        elseif page.Prompt == 'BirthSign' and (step == 4 or step == 5) then
            SelectRecord(dialog.List, 'moonshadow sign')
            dialog.OkButton:FireActivated({})
        else
            error('Unexpected menu ' .. page.Prompt)
        end
    end
end)
