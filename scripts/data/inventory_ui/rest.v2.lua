local Services = Numidium.Services
local RestDialog = require('scripts.numidium-v2.morrowind.ui.rest_dialog')
local rest = RestDialog.new()
local scenario = "Rest"
local mode = if scenario == 'Wait' then 'Wait' else 'Rest'
local wake = scenario == 'Wake'
local duration = if mode == 'Wait' then 24 else 2
local messages = require('scripts.numidium-v2.morrowind.ui.message_stack').Get()
local inputReady = false
local stage = 'Initialize'
local frame = 0
local levelUps = 0
local checkedProgress = false
local checkedReveal = false

rest:Mount()

Services.PlayerControlService.InputStep:Connect(function(state)
    assert(state.Private, 'Single-player input must identify its session')
    inputReady = state.UiEnabled and state.Window == 'None' and not state.Dead
end)

Services.RunService.PreRender:Connect(function()
    frame += 1
    local actor = Services.PlayerService.LocalPlayer.Actor

    if rest.ProgressPanel and rest.ProgressPanel.Visible then
        assert(rest.Shade.Opacity == 1)
        local panel = rest.ProgressPanel.AbsoluteSize
        local bar = rest.Progress.Root.AbsoluteSize

        assert(panel.X == 219 and panel.Y == 40 and bar.X == 199 and bar.Y == 20)
        assert(rest.Progress.Caption.Text == rest.Progress.Current .. '/' .. rest.TotalHours)

        if not checkedProgress then
            local saving = messages.Messages[1] and messages.Messages[1].Text == 'Saving...'
            assert((saving == true) == (not wake))
            checkedProgress = true
        end
    end

    if rest.FadingIn and not checkedReveal then
        assert(rest.Shade.Opacity == 1)
        local date = Services.TimeService:GetTime()
        assert(date.DaysPassed == (if mode == 'Wait' then 2 else 1))
        assert(date.Hour == (if scenario == 'Rest' then 11 else 9))
        checkedReveal = true
    end

    if frame == 220 and stage ~= 'Passed' then
        error('Timed out at stage ' .. stage)
    end

    if stage == 'Initialize' and actor and actor:GetAttribute('ReadyForTest') and actor:GetAttribute('RestEnabled') then
        if wake then
            stage = 'Open'
        elseif inputReady then
            rest:Request()
            stage = if scenario == 'Enemy' then 'Blocked' else 'Open'
        end
    elseif stage == 'Blocked' then
        assert(not rest.Dialog and not Services.UIService:IsPaused())
        assert(Services.TimeService:GetTime().Hour == 9)

        for _, message in messages.Messages do
            if message.Text == Services.L10NService:GetGameString('sNotifyMessage2', '') then
                stage = 'Passed'
                print('ENEMY_PASSED')
            end
        end
    elseif stage == 'Open' and rest.Dialog and Services.UIService:IsPaused() then
        assert(rest.Mode == mode, rest.Mode)
        assert(rest.CanHeal == (scenario == 'Rest'))
        assert(rest.Slider.Value == 1 and rest.Amount.Text == '1 Hours')
        assert(rest.Date.Text:find('Day 1') and Services.UIService:IsPaused(), rest.Date.Text)
        assert(rest.Dialog.Panel.AbsoluteSize.X >= 276 and rest.Dialog.Panel.AbsoluteSize.Y == 144)
        local panel = rest.Dialog.Panel.AbsoluteSize
        assert(rest.Slider.Root.AbsoluteSize.X >= panel.X - 26)

        if mode == 'Wait' then
            assert(panel.X > 300 and rest.Description.Text:find('illegal'))
        elseif wake then
            assert(panel.X == 276)
        end

        if wake then
            rest:Submit('Start')
            stage = 'Finish'
        else
            rest.Channel:FireServer('Start', rest.Revision, 25)
            stage = 'Rejected'
        end
    elseif stage == 'Rejected' and not rest.Dialog then
        assert(Services.TimeService:GetTime().Hour == 9)
        rest:Request()
        stage = 'ChooseHours'
    elseif stage == 'ChooseHours' and rest.Dialog then
        rest:OnGamepad({ButtonName = 'rightshoulder'})
        assert(rest.Slider.Value == 24)

        if mode == 'Rest' then
            rest:OnGamepad({ButtonName = 'leftshoulder'})
            rest:OnKey({ScanCodeName = 'Up'})
        end

        assert(rest.Slider.Value == duration and rest.Amount.Text == duration .. ' Hours')
        rest:Submit('Start')
        stage = 'Progress'
    elseif stage == 'Progress' and rest.Progress and rest.Progress.Current == duration then
        stage = 'Resume'
    elseif stage == 'Resume' and rest.Allocation and not rest.Allocation.Pending then
        local level = rest.Allocation
        assert(mode == 'Rest' and Services.UIService:IsPaused() and level.Count == 3)
        assert(level.Level == actor.Morrowind.Stats.Level + 1)
        levelUps += 1
        level:Submit()
        assert(messages.Messages[1].Text == Services.L10NService:GetGameString('sNotifyMessage36', ''))
        level:Toggle('Strength')
        assert(not level.Coins[1].Visible and level.Rows.Strength.Coin.Visible)
        level:Toggle('Strength')
        assert(level.Coins[1].Visible and not level.Rows.Strength.Coin.Visible)
        level:Toggle('Agility')
        level:Toggle('Endurance')
        level:Toggle('Intelligence')
        level:Toggle('Strength')
        assert(not level.Rows.Intelligence.Coin.Visible and #level.Selected == 3)
        level:Submit()
    elseif stage == 'Resume' and not rest.Dialog and not Services.UIService:IsPaused() then
        assert(actor:GetAttribute('HoursPassed') == duration)
        assert((actor:GetAttribute('Health') > 10) == (mode == 'Rest'))
        assert(checkedProgress and checkedReveal)
        assert(levelUps == (if mode == 'Rest' then 1 else 0))
        assert(not Services.UIService:IsPaused())

        if mode == 'Rest' then
            assert(actor.Morrowind.Stats.LevelProgress == 1 and not actor.Morrowind.Stats.CanLevelUp)
            stage = 'UntilHealed'
            rest:Request()
        else
            stage = 'Passed'
            print('WAIT_PASSED')
        end
    elseif stage == 'UntilHealed' and rest.Dialog then
        assert(rest.CanHeal)
        rest:OnGamepad({ButtonName = 'x'})
        stage = 'Finish'
    elseif stage == 'Finish' and not rest.Dialog and not Services.UIService:IsPaused() then
        stage = 'Passed'

        if wake then
            assert(checkedProgress and checkedReveal and levelUps == 0)
            assert(actor:GetAttribute('MapMenuEnabled') and Services.TimeService:GetTime().Hour == 9)
            print('WAKE_PASSED')
        else
            assert(actor:GetAttribute('Health') == actor:GetAttribute('MaxHealth'))
            print('REST_PASSED')
        end
    end
end)
