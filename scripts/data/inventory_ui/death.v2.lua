local Services = Numidium.Services
local RunService = Services.RunService
local SaveService = Services.SaveService
local PauseMenu = require('scripts.numidium-v2.morrowind.ui.pause_menu')
local menu = PauseMenu.new()
local frames = 0
local stage = 'Death'

menu:Mount()
Services.NetworkService:StartSinglePlayer("Balmora, Caius Cosades' House")

local function TestFrame()
    frames += 1
    assert(frames < 600, 'Death test timed out during ' .. stage)

    if RunService:GetGameState() == 'Ended' and menu.Root.Visible then
        assert(not SaveService:CanSnapshot())
        assert(not menu.Confirmation:IsOpen())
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
