local game = require('scripts.numidium-v2.game')
local Services = Numidium.Services
local TimeService = assert(Services.TimeService)
local actor = Services.PlayerService.LocalPlayer.Actor
local initial = TimeService:GetTime()
print('WORLD_START_SECONDS', initial.SimulationSeconds)
local combat = assert(Services.CombatService)
assert(not combat.Attack and not combat.ServeJail and type(combat:GetSpells()) == 'table')

assert(not TimeService.SetTimeScale and not TimeService.OnRestRequested)
assert(not Services.SimulationService)
local exterior = actor.Parent:GetAttribute('GridX') ~= nil

game.StartWorldUI()

-- A direct request must also respect the hosted time policy.
local rest = Services.ReplicationService:GetEvent('Numidium.Rest')
rest.OnClientEvent:Connect(function() error('Unexpected multiplayer rest menu') end)
rest:FireServer('Open')

local animationService = assert(Services.AnimationService)
local animator = assert(actor.Animator)
assert(animator.IsLocal and animator.Actor == actor and animator:HasAnimation('idle'))
assert(table.find(animationService:GetAnimators(), animator))
assert(not pcall(function()
    animator:LoadAnimation('missing-animation')
end))

assert(not Services.MWScriptService)
if string.lower(actor.Parent.Name) == 'imperial prison ship' then
    if initial.SimulationSeconds == 0 then
        local foundJiub = false

        for _, resident in animationService:GetAnimators() do
            if resident.Actor.Name == 'Jiub' then
                assert(resident.Grounded, 'Jiub was airborne when the first snapshot arrived')
                foundJiub = true
            end
        end

        assert(foundJiub, 'Opening snapshot did not contain Jiub')
    end

    local hatch = assert(Services.WorldService:GetObjectById('397569'))
    local sounds = assert(hatch.Record.Morrowind)
    assert(hatch:IsA('Door') and table.isfrozen(sounds) and #sounds.OpenSoundId > 0)
    assert(Services.ActivationService.Activated)
    assert(not pcall(function()
        Services.SoundService:PlaySoundAt(sounds.OpenSoundId, Numidium.Vector3.new(0/0, 0, 0))
    end))
    assert(type(Services.SoundService:PlaySoundAt(sounds.OpenSoundId, hatch.Position)) == 'boolean')

    assert(Services.InventoryViewService:GetMode() == 'Disabled')
    for _, menu in {'Inventory', 'Magic', 'Map', 'Stats'} do
        assert(actor:GetAttribute(menu .. 'MenuEnabled') == false)
    end

    local UI = Numidium.UI
    local label = UI.TextLabel.new()
    assert(not label.TextWrapped and label.MinWidth == nil and label.MaxHeight == nil)
    label.Text = 'Numidium Numidium'
    label.TextWrapped = true
    label.FitHeightToContent = true
    label.FitWidthToContent = true
    label.Padding = UI.Insets.new(4, 3, 4, 3)

    local word = Services.FontService:MeasureText('Numidium', {Font = label.Font, TextSize = label.TextSize})
    label.MaxWidth = word.X + 8
    assert(label.AbsoluteSize.X == word.X + 8 and label.AbsoluteSize.Y == word.Y * 2 + 6)
    assert(label.Text == 'Numidium Numidium')
    label.MaxHeight = word.Y
    assert(label.AbsoluteSize.Y == word.Y)
    assert(not pcall(function() label.MinHeight = word.Y + 1 end) and label.MinHeight == nil)
    label.MaxHeight = nil
    label.MaxWidth = nil
    assert(label.AbsoluteSize.Y == word.Y + 6)
    label.Text = 'Numidium\nNumidium'
    assert(label.AbsoluteSize.Y == word.Y * 2 + 6)
    label.Text = 'WWWW'
    label.MaxWidth = Services.FontService:MeasureText('W', {Font = label.Font, TextSize = label.TextSize}).X + 8
    assert(label.AbsoluteSize.Y == word.Y * 4 + 6)
    label.TextWrapped = false
    assert(label.AbsoluteSize.Y == word.Y + 6)
    label:Destroy()

    local MessageStack = require('scripts.numidium-v2.morrowind.ui.message_stack')
    local MessagePrompt = require('scripts.numidium-v2.morrowind.ui.message_prompt')
    local nameSent = false
    local messages
    local prompt
    local frames = 0
    local voiceRevision = nil
    local speaker
    local gesture
    local pausedProgress
    local sawKey = false
    local stopped = false
    local finished = false

    Services.RunService.PreRender:Connect(function()
        local page = Services.InteractionService:GetCurrent()

        local line = Services.InteractionService:GetSpeech()

        if line and line.Revision ~= voiceRevision then
            speaker = assert(line.Speaker and line.Speaker.Animator)
            assert(not speaker.IsLocal and speaker.Actor.Name == 'Jiub')
            assert(speaker.LookTarget == actor and math.abs(speaker.HeadYaw) + math.abs(speaker.HeadPitch) > 0)
            assert(animator.BaseAnimation == 'idle' and speaker.BaseAnimation == 'idle')

            gesture = speaker:LoadAnimation('idle3')
            gesture.BlendMask = animationService.BlendMask.UpperBody
            gesture.KeyReached:Connect(function(key)
                sawKey = sawKey or string.find(key, 'idle3:', 1, true) == 1
            end)
            gesture.Stopped:Connect(function(name)
                stopped = name == 'idle3'
            end)
            gesture:Play()

            local shared = MessageStack.Get()

            if Services.SettingsService.Interface.Subtitles then
                assert(shared.Messages[1].Text == line.Text)
            else
                assert(not shared.Messages[1] or shared.Messages[1].Text ~= line.Text)
            end

            voiceRevision = line.Revision
            Services.InteractionService:FinishSpeech(voiceRevision)
        elseif page and page.Prompt == 'Name' and not nameSent then
            assert(voiceRevision and actor:GetAttribute('PlayerControlsDisabled'))
            local field = UI.Root:FindFirstDescendantByName('CharacterName')

            if field and Services.UIService:GetFocusedWidget() == field then
                assert(field.AbsoluteSize.X == 300 and field.AbsoluteSize.Y == 30)
                field.Text = 'Test Prisoner'
                nameSent = Services.InteractionService:Choose(page.Revision, 1, field.Text)
            end
        end

        if finished or actor:GetAttribute('Name') ~= 'Test Prisoner' then
            return
        end

        frames += 1

        if frames == 1 then
            local hud = assert(UI.Root:FindFirstDescendantByName('HUD'))

            for _, name in {'Vitals', 'InventoryIndicator', 'MagicIndicator'} do
                assert(not hud:FindFirstDescendantByName(name).Visible, name .. ' unlocked on the ship')
            end

            assert(not hud:FindFirstDescendantByName('Minimap').Visible, 'Minimap unlocked on the ship')
            assert(not hud:FindFirstDescendantByName('ActiveEffects').Visible, 'Magic unlocked on the ship')

            -- A resumed world has already passed the opening line.
            if voiceRevision then
                assert(gesture.IsPlaying and speaker.BaseAnimation == 'idle' and speaker.UpperAnimation == 'idle3')
                pausedProgress = gesture.Progress
            end

            messages = MessageStack.new()

            for i = 1, 4 do
                messages:Show('Notice ' .. i)
            end

            prompt = MessagePrompt.ShowChoices(
                'W and S move forward and back. A and D move side to side, and the mouse looks around.',
                {'Ok'}, function() end)
        elseif frames == 5 then
            assert(Services.UIService:IsPaused())
            if voiceRevision then
                assert(gesture.IsPlaying and gesture.Progress == pausedProgress)
            end

            local boxes = messages.Rows

            assert(#boxes == 3 and boxes[1].Label.Text == 'Notice 4')
            assert(boxes[2].Label.Text == 'Notice 3' and boxes[3].Label.Text == 'Notice 2')
            assert(boxes[1].Box.Root.AbsolutePosition.Y < boxes[2].Box.Root.AbsolutePosition.Y)
            assert(boxes[3].Box.Root.AbsoluteSize.X == 320)
            assert(boxes[3].Box.Root.AbsoluteSize.Y == boxes[3].Label.TextSize + 20)
            local background = boxes[3].Box.Root:FindFirstDescendantByName('Background')
            assert(math.abs(background.Opacity - Services.SettingsService.Interface.MenuOpacity) < 0.001)

            local size = prompt.Modal.Content.AbsoluteSize
            assert(size.X <= 422 and size.X > 300 and size.Y < 120)
            prompt:Destroy()
            messages:Update(30)
            assert(#boxes == 0 and #messages.Messages == 0)
            messages.Root:Destroy()

            local limited = MessageStack.new(2)

            limited:Show('Oldest')
            limited:Show('A much longer message that must remain visible.')
            limited:Show('Short')
            assert(#limited.Rows == 2 and limited.Rows[1].Label.Text == 'Short')

            limited:Update(1)
            assert(#limited.Rows == 1 and limited.Rows[1].Label.Text == 'A much longer message that must remain visible.')
            limited.Root:Destroy()
        elseif frames == 9 then
            assert(not Services.UIService:IsPaused())
            if voiceRevision then
                assert(gesture.Progress > pausedProgress)
                gesture:Stop()
            end
        elseif frames == 13 then
            if voiceRevision then
                assert(sawKey and stopped and not gesture.IsPlaying and speaker.UpperAnimation == 'idle')
            end

            finished = true
            print('SINGLEPLAYER_PASSED')
        end
    end)

    return
end

print('Test starting cell', actor.Parent.Name)

if not exterior then
    local played = {}
    local phases = {}
    local swings = 0
    local heldAgain = false

    Services.ReplicationService:GetEvent('Numidium.Sound3D').OnClientEvent:Connect(function(source, sound, volume, pitch)
        if source == actor and sound == 'Weapon Swish' then
            assert(math.abs(pitch - 1.15) < 0.001 and math.abs(volume - 1) < 0.001)
            swings += 1
        end
    end)

    local finished = false

    Services.RunService.PreRender:Connect(function()
        if finished then
            return
        end

        if not animator.FirstPerson then
            local phase = actor:GetAttribute('AttackPhase')

            if phase then
                assert(actor:GetAttribute('AttackType') == 'slash')

                -- UpperAnimation reflects the previous draw. After wind-up there must
                -- be no idle frame between release, impact and follow-through.
                if phase == 'Hold' or phase == 'Strike' or phase == 'Recovery' then
                    assert(animator.UpperAnimation == 'handtohand', 'Lost the punch pose during ' .. phase)
                end

                if phase == 'Strike' and not phases.Strike then
                    local strike = animator:LoadAnimation('handtohand')
                    local follow = animator:LoadAnimation('handtohand')
                    local duration = actor:GetAttribute('AnimationEnd') - actor:GetAttribute('AnimationStart')

                    strike.StartKey = 'slash max attack'
                    strike.StopKey = 'slash hit'
                    follow.StartKey = 'slash large follow start'
                    follow.StopKey = 'slash large follow stop'

                    assert(math.abs(duration - strike.Length - follow.Length) < 0.001,
                        string.format('SERVER timing %.4f differs from slash %.4f + recovery %.4f', duration, strike.Length, follow.Length))
                end

                if not phases[phase] then
                    print('Test attack phase', phase, animator.UpperAnimation)
                end

                if phase == 'Hold' and phases.Recovery then
                    heldAgain = true
                end

                phases[phase] = true
            end

            if not played[animator.UpperAnimation] then
                print('Test upper animation', animator.UpperAnimation)
            end

            played[animator.BaseAnimation] = true
            played[animator.UpperAnimation] = true
        elseif played.walkforward and played.runback and played.idlesneak and played.idlehh
            and played.handtohand and played.spellcast and animator.Stance == 'Spell' then
            finished = true
            assert(phases.Windup and phases.Hold and phases.Strike and phases.Recovery and heldAgain and swings == 2,
                'Expected a second hold after recovery and one spatial swish per release')
            print('ANIMATION_PASSED')
        end
    end)
end

local function CheckNeighboringObjects()
    local hasActor = false
    local hasContainer = false
    local hasActivator = false
    local hasItem = false

    for _, cell in Services.WorldService:GetCells() do
        if cell == actor.Parent or cell:GetAttribute('GridX') == nil then
            continue
        end

        for _, object in cell:GetChildren() do
            hasActor = hasActor or object:IsA('NPC') or object:IsA('Creature')
            hasContainer = hasContainer or object:IsA('Container')
            hasActivator = hasActivator or object:IsA('Activator')
            hasItem = hasItem or object:IsA('Item')
        end
    end

    assert(hasActor, 'Exterior snapshot is missing neighboring actors')
    assert(hasContainer, 'Exterior snapshot is missing neighboring containers')
    assert(hasActivator, 'Exterior snapshot is missing neighboring activators')
    assert(hasItem, 'Exterior snapshot is missing neighboring items')
end

local checked = false
local request = combat:RequestCast('unknown-test-spell')

Services.RunService.PreRender:Connect(function()
    if checked then
        return
    end

    local time = TimeService:GetTime()

    if time.SimulationSeconds >= initial.SimulationSeconds + 0.5 then
        if actor:GetAttribute('LastCombatRequest') ~= request then
            return
        end

        assert(actor:GetAttribute('CombatAccepted') == false and actor:GetAttribute('Health') > 0)
        checked = true
        assert(time.Hour > initial.Hour)

        if exterior then
            assert(actor.Parent:GetAttribute('Weather') ~= nil)
            CheckNeighboringObjects()
            print(if actor.Parent:GetAttribute('GridY') == -9 then 'SKIPMENU_PASSED' else 'EXTERIOR_PASSED')
            return
        end

        assert(actor.Parent.Name == 'Balmora, Guild of Mages')

        for _, object in actor.Parent:GetChildren() do
            if object:IsA('NPC') then
                print('NETWORK_PASSED')
                return
            end
        end

        error('No replicated NPC in active cell')
    end
end)
