local Services = OpenMW.Services
local RunService = Services.RunService
local SaveService = Services.SaveService
local PauseMenu = require('scripts.omw-v2.morrowind.ui.pause_menu')
local menu = PauseMenu.new()
local frames = 0
local stage = 'Save'

menu:Mount()

local function TestFrame()
    frames += 1
    assert(frames < 600, 'Death test timed out during ' .. stage)

    if stage == 'Save' and frames >= 10 then
        assert(SaveService:CanSave() and not SaveService:GetLastSave())
        assert(menu:Open())
        stage = 'Write'
    elseif stage == 'Write' then
        assert(Services.UIService:IsPaused())
        local save = assert(SaveService:CreateSave('Before death'))

        save.Completed:Connect(function(result)
            assert(result == 'Saved', result)
            assert(SaveService:GetLastSave().Description == 'Before death')
            menu:Resume()
            stage = 'Death'
        end)

        stage = 'Saving'
    elseif stage == 'Death' and menu.Confirmation:IsOpen() then
        assert(RunService:GetGameState() == 'Ended')
        assert(menu.Confirmation.Message.Text:find('Before death', 1, true))
        menu.Confirmation.Yes:FireActivated({})
        stage = 'Load'
    elseif stage == 'Load' and RunService:GetGameState() == 'Running' then
        assert(not menu.Root.Visible and SaveService:GetLastSave().Description == 'Before death')
        print('DEATH_PASSED')
        Services.MenuService.Quit()
    end
end

RunService.PreRender:Connect(function()
    local success, message = pcall(TestFrame)

    if not success then
        print('DEATH_FAILED', stage, message)
        Services.MenuService.Quit()
    end
end)
