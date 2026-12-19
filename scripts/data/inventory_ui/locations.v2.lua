local Services = Numidium.Services
local Content = Services.ContentService
local Network = Services.NetworkService
local Saves = Services.SaveService
local SavePreview = require('scripts.numidium-v2.morrowind.ui.save_games.preview')
local cellId = 'Esm3ExteriorCell:-2:-9'
local frame = 0
local stage = 'Start'
local worldId, characterId

local function CheckPreview()
    local character = Saves:GetWorldCharacters(worldId)[1]
    local slot = Saves:GetSnapshots(worldId, characterId)[1]

    assert(character.Id == characterId and character.CellId == cellId, character.CellId)
    assert(character.CellName == 'Seyda Neen', character.CellName)
    assert(slot.Metadata.CellId == cellId and slot.Metadata.CellName == 'Seyda Neen', slot.Metadata.CellName)
    local title = Saves:GetWorlds()[1].Name
    assert(title:find('Seyda Neen', 1, true), title)

    local preview = SavePreview.new()
    preview.Root.Parent = Numidium.UI.Root
    preview:ShowSlot(slot, character.PlayerName)
    assert(preview.Info.Text:match('^Seyda Neen\n'), preview.Info.Text)
    preview.Root:Destroy()
end

local function CheckLocations()
    frame += 1
    assert(frame < 600, 'Timed out in ' .. stage)

    if stage == 'Start' then
        assert(Content:GetCellName(cellId) == 'Seyda Neen')
        assert(Content:GetCellName('cell:Esm3ExteriorCell:-3:-3') == 'Balmora')
        assert(Content:GetCellName('imperial prison ship') == 'Imperial Prison Ship')
        assert(Content:GetCellName('Esm3ExteriorCell:-1:-9') == 'Bitter Coast Region')

        Network:StartSinglePlayer(cellId)
        stage = 'Save'
    elseif stage == 'Save' and Saves:CanSnapshot() then
        worldId, characterId = Network:GetWorldId(), Network:GetCharacterId()
        stage = 'Saving'

        local request = assert(Saves:SaveSnapshot('Outside the office', 'Manual'))
        request.Completed:Connect(function(result)
            assert(result == 'Saved', result)
            stage = 'Preview'
        end)
    elseif stage == 'Preview' then
        CheckPreview()
        Services.MenuService.ReturnToTitle()
        stage = 'Title'
    elseif stage == 'Title' and not Network:IsConnected() and Services.RunService:GetGameState() == 'NoGame' then
        CheckPreview()
        print('LOCATIONS_PASSED')
        Services.MenuService.Quit()
    end
end

Services.RunService.PreRender:Connect(function()
    local success, message = pcall(CheckLocations)

    if not success then
        print('LOCATIONS_FAILED', stage, message)
        Services.MenuService.Quit()
    end
end)
