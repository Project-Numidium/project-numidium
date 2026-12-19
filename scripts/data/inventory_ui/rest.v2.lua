local Services = Numidium.Services
local Dialogue = require('scripts.numidium-v2.morrowind.ui.dialogue')
local dialogue = Dialogue.new()
local frame = 0

dialogue:Mount()

Services.RunService.PreRender:Connect(function()
    frame += 1

    if frame == 8 then
        local page = assert(dialogue.Page, 'Missing rest request')

        assert(page.Hours and dialogue.Modal.Root.Visible and dialogue.Hours == 1)
        assert(not Services.InteractionViewService:Choose(page.Revision, 1, 25))
        dialogue.Hours = 2
        dialogue:Choose(1)
    elseif frame == 60 then
        assert(not dialogue.Modal.Root.Visible and not dialogue.Page)
        print('REST_PASSED')
    end
end)
