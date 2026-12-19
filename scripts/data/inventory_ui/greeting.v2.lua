local Services = Numidium.Services
local Dialogue = require('scripts.numidium-v2.morrowind.ui.dialogue')
local dialogue = Dialogue.new()
local frame = 0

dialogue:Mount()

Services.RunService.PreRender:Connect(function()
    frame += 1

    if frame == 10 then
        local page = assert(dialogue.Page, 'Missing greeting')

        assert(dialogue.Modal.Root.Visible and page.Title == 'Caius Cosades')
        assert(Services.UIService:IsInputCaptured() and Services.UIService:GetFocusedWidget())
        assert(#page.Text > 0 and #page.Options > 0 and page.Disposition ~= nil)
        assert(not Services.InteractionViewService:Choose(page.Revision + 1, 0))
        dialogue:Choose(0)
    elseif frame == 15 then
        assert(not dialogue.Modal.Root.Visible and not dialogue.Page)
        print('GREETING_PASSED')
    end
end)
