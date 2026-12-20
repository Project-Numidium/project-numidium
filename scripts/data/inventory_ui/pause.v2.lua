local Services = Numidium.Services
local clock = Services.TimeService
local ui = Services.UIService
local Dialogue = require('scripts.numidium-v2.morrowind.ui.dialogue')
local MapController = require('scripts.numidium-v2.morrowind.map_controller')
local Controller = require('scripts.numidium-v2.morrowind.ui.inventory.controller')
local HUD = require('scripts.numidium-v2.morrowind.ui.hud.controller')
local shared = MapController.new()
local hud = HUD.new(shared)
local inventory = Controller.new(shared)
local dialogue = Dialogue.new()

hud:Mount()
inventory:Mount()
dialogue:Mount()

local nested = Numidium.UI.Morrowind.MessageModal.new(Numidium.UI.Root)
local frame = 0
local first, second, pausedAt, request
local resolved = false
local sawBothSubtitles = false

Services.InventoryService.Resolved:Connect(function(result)
    if result.Sequence == request then
        resolved = result.Applied
    end
end)

local function CheckFrozen()
    assert(ui:IsPaused() and clock:GetTime().SimulationSeconds == pausedAt, 'Simulation advanced while paused')
end

Services.RunService.PreRender:Connect(function()
    local page = Services.InteractionService:GetCurrent()

    local notices = dialogue.Messages.Messages

    if frame == 0 and (not page or page.Prompt ~= 'Message') then
        if #notices == 2 and notices[1].Text == 'Second test subtitle' and notices[2].Text == 'First test subtitle' then
            sawBothSubtitles = true
        end

        return
    end

    frame += 1
    local now = clock:GetTime().SimulationSeconds

    if frame == 10 then
        assert(ui:IsPaused() and ui:IsInputCaptured())

        assert(sawBothSubtitles, 'Consecutive subtitles did not overlap')
        assert(#notices == 3, 'Expected one subtitle, one journal update and one bottom notification, got ' .. #notices)
        assert(notices[3].Text == 'Second test subtitle')
        assert(notices[1].Text == 'Test bottom notification')
        assert(notices[2].Text == Services.L10NService:GetGameString('sJournalEntry', ''))

        pausedAt = now
    elseif frame == 20 then
        nested.Open()
    elseif frame == 30 then
        CheckFrozen()
        nested.Close()
    elseif frame == 50 then
        CheckFrozen()
        first = assert(clock:Pause())
        second = assert(clock:Pause())
        assert(dialogue:Choose(1))
    elseif frame == 80 then
        assert(not page and not ui:IsInputCaptured(), 'Message failed to close during pause')
        first:Release()
        first:Release()
    elseif frame == 115 then
        CheckFrozen()
        second:Release()
    elseif frame == 155 then
        assert(not ui:IsPaused() and now > pausedAt)
        assert(hud.Root.Visible and hud.Minimap.Root.Visible, 'HUD did not return after the modal')
        inventory.Requested = true
    elseif frame == 170 then
        assert(inventory.Capture and ui:IsPaused())
        pausedAt = now
        request = assert(Services.InventoryService:Request('Close'))
    elseif frame == 210 then
        CheckFrozen()
        assert(resolved, 'No inventory response during pause')
        Services.InventoryViewService:SetPinned(true)
        inventory:Close()
    elseif frame == 250 then
        assert(inventory.Windows.Root.Visible and not inventory.Windows.Root.Enabled)
        assert(not ui:IsPaused() and now > pausedAt)
        print('PAUSE_PASSED')
    end
end)
