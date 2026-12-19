local hosted = false
local Services = Numidium.Services
local RunService = Services.RunService
local Network = Services.NetworkService
local Saves = Services.SaveService
local Camera = Services.CameraService.CurrentCamera
local Mode = Numidium.Enum.CameraMode
local PauseMenu = require('scripts.numidium-v2.morrowind.ui.pause_menu')
local menu = PauseMenu.new()
local frame = 0
local stage = 'Start'
local deadFrames = 0
local wasDead = false
local revivals = 0
local world, character

menu:Mount()

Network.Connected:Connect(function()
    if hosted then
        Network:EnterWorld()
    end
end)

RunService.WorldEntered:Connect(function()
    if stage == 'Reload' then
        assert(Network:GetWorldId() == world and Network:GetCharacterId() == character)
        assert(RunService:GetGameState() == 'Running' and not menu.Root.Visible)
        print('PRIVATE_DEATH_PASSED')
        Services.MenuService.Quit()
        return
    end

    Camera:SetMode(Mode.FirstPerson, true)
    stage = 'Save'
end)

Services.PlayerControlService.InputStep:Connect(function(state)
    if state.Dead then
        deadFrames += 1
    elseif wasDead then
        revivals += 1
    end

    wasDead = state.Dead
end)

local function TestFrame()
    frame += 1
    assert(frame < 1800, 'Timed out during ' .. stage)

    if frame == 2 then
        if hosted then
            Network:Host(25473, 'Balmora, Guild of Mages')
        else
            Network:StartSinglePlayer('Balmora, Guild of Mages')
        end
    elseif stage == 'Save' then
        if not hosted then
            world, character = Network:GetWorldId(), Network:GetCharacterId()
            assert(Saves:SaveSnapshot('Before the fall', 'Manual'))
        end

        stage = 'Death'
    elseif stage == 'Death' and deadFrames > 2 then
        assert(not wasDead or Camera.Mode == Mode.ThirdPerson, 'Death did not switch the camera')

        if hosted then
            if revivals == 2 then
                print('HOST_DEATH_PASSED')
                Services.MenuService.Quit()
            end

            assert(not menu.Root.Visible and RunService:GetGameState() == 'Running')
        elseif menu.Root.Visible then
            assert(deadFrames > 10, 'Animation cut short')
            assert(RunService:GetGameState() == 'Ended' and not Saves:CanSnapshot())
            assert(menu.Confirmation:IsOpen() and menu.Confirmation.Message.Text:find('Before the fall'))
            menu.Confirmation.No:FireActivated({})
            assert(menu.Area.Visible and not menu.Confirmation:IsOpen())

            menu:OnKeyDown({ScanCodeName = 'Escape'})
            menu:OnGamepadButtonDown({ButtonName = 'start'})
            menu:Resume()
            assert(menu.Root.Visible and Services.UIService:IsInputCaptured())
            assert(not menu.Root:FindFirstDescendantByName('ReturnGame'))

            stage = 'Reload'
            menu:OfferLastSave()
            menu.Confirmation.Yes:FireActivated({})
        end
    end
end

RunService.PreRender:Connect(function()
    local success, message = pcall(TestFrame)

    if not success then
        print('DEATH_SESSION_FAILED', stage, message)
        Services.MenuService.Quit()
    end
end)
