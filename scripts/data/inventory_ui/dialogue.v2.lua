local Conversation = require('scripts.numidium-v2.morrowind.ui.conversation.window')
local Keywords = require('scripts.numidium-v2.morrowind.keywords')
local Services = Numidium.Services
local target = {Name = 'Fargoth'}
local window
local frame = 0
local selected

local function ShowResponse(text)
    window:Show({
        Revision = frame,
        CanClose = true,
        Text = text,
        Options = {'Buy', 'Sell', 'Travel', 'little advice', 'ring', 'Persuasion'},
        Data = {
            Disposition = 45, Services = 3, Persuasion = 6,
            Topic4 = 'Available', Topic5 = 'Exhausted',
        },
    })
end

local function CheckLayout()
    frame += 1

    if frame == 1 then
        local matches = Keywords.Find('SpRING RING little Advice', {ring = true, advice = true, ['little advice'] = true})
        assert(#matches == 2 and matches[1].First == 8 and matches[2].Topic == 'little advice')

        window = Conversation.new(target, function(index) selected = index end)
        window.Root.Position = Numidium.UI.LayoutVector.new(0, 8, 0, 8)
        window.Root.Size = Numidium.UI.LayoutVector.new(0, 512, 0, 202)
        ShowResponse('I swear they took my RING. Here is a little advice.')
    elseif frame == 12 then
        local root = window.Root
        local buttons = root:FindAllDescendantsByName('DialogueTopic')
        local links = root:FindAllDescendantsByName('TopicLink')

        assert(#buttons == 5 and #links >= 2, 'Missing topic buttons or keyword links')
        assert(buttons[1].AbsoluteSize.Y >= 14 and links[1].AbsoluteSize.X > 0, 'Collapsed buttons')
        assert(root:FindFirstDescendantByName('ServicesDivider'))
        local scroll = window.Topics.Scroll
        scroll.SetPosition(0, 100)
        local _, offset = scroll.GetPosition()

        assert(offset > 0, 'Topic list did not scroll')
        window:SelectTopic(5)
        assert(selected == 5)

        window:Show({
            Revision = frame,
            CanClose = false,
            Text = 'Have you seen my ring?',
            Options = {'No.', 'Here it is.'},
            Data = {Disposition = 45, Heading = 'ring', Answering = true, JournalUpdated = true},
        })
    elseif frame == 23 then
        window:SelectTopic(0)
        window:SelectTopic(4)
        assert(selected == 5 and not window.Goodbye.Root.Enabled and not window.Topics.Rows.Enabled)
        assert(window.Root:FindFirstDescendantByName('JournalUpdate'))
        assert(#window.Root:FindAllDescendantsByName('DialogueAnswer') == 2)
        ShowResponse(string.rep('Another long answer about the ring. ', 20))
    elseif frame == 35 then
        local _, y = window.Scroll.GetPosition()

        assert(y > 0 and #window.History == 3, 'Transcript did not scroll')
        assert(window.Goodbye.Root.Enabled and not window.Root:FindFirstDescendantByName('DialogueAnswer'))
        window.Root.Size = Numidium.UI.LayoutVector.new(0, 620, 0, 320)
    elseif frame == 48 then
        assert(window.Width > 365, 'Transcript did not reflow after resize')
        window:AppendJournal()
        local ring = {Record = {Name = 'Engraved Ring of Healing'}, Count = 1}
        local gold = {Record = {Name = 'Gold'}, Count = 50}

        window:AppendInventoryChange({Action = 'Unequip', Acquired = false, Items = {ring}})
        window:AppendInventoryChange({Action = 'Destroy', Acquired = false, Items = {ring}})
        window:AppendInventoryChange({Action = 'Create', Acquired = true, Items = {gold}})
        window:AppendInventoryChange({Action = 'Create', Acquired = true, Items = {ring}})
        window:AppendInventoryChange({Action = 'Destroy', Acquired = false, Items = {gold}})
        window:Show(window.Page)
    elseif frame == 53 then
        assert(#window.Root:FindAllDescendantsByName('JournalUpdate') == 2)
        local updates = window.Root:FindAllDescendantsByName('InventoryUpdate')

        assert(#updates == 4, 'Expected only committed additions and removals')
        assert(updates[1].Text == 'Engraved Ring of Healing has been removed from your inventory.')
        assert(updates[2].Text == '50 Gold has been added to your inventory.')
        assert(updates[3].Text == 'Engraved Ring of Healing has been added to your inventory.')
        assert(updates[4].Text == '50 Gold has been removed from your inventory.')
        assert(updates[1].AbsoluteSize.Y > 0)
        window:Destroy()
        print('DIALOGUE_PASSED')
        Services.MenuService.Quit()
    end
end

Services.RunService.PreRender:Connect(function()
    local success, message = pcall(CheckLayout)

    if not success then
        print('DIALOGUE_FAILED', frame, message)
        Services.MenuService.Quit()
    end
end)
