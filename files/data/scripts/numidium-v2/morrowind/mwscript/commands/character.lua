local controls = {
    'PlayerControls', 'PlayerFighting', 'PlayerJumping', 'PlayerLooking',
    'PlayerMagic', 'PlayerViewSwitch', 'VanityMode',
}

local menus = {
    Name = 'What is your name?',
    Race = 'Choose a race',
    Class = 'Choose a class',
    BirthSign = 'Choose a birthsign',
    Review = 'Confirm your character',
}

local function OpenMenu(command, name, service)
    service:RegisterCommand(command, function(context)
        context:Prompt(name, menus[name])
    end)
end

return function(service)
    for _, control in ipairs(controls) do
        local key = control .. 'Disabled'

        service:RegisterCommand('Disable' .. control, function(context)
            context:SetProfile(key, true)
        end)
        service:RegisterCommand('Enable' .. control, function(context)
            context:SetProfile(key, false)
        end)
        service:RegisterFunction('Get' .. key, function(context)
            return context.Actor:GetAttribute(key) == true
        end)
    end

    OpenMenu('EnableNameMenu', 'Name', service)
    OpenMenu('EnableRaceMenu', 'Race', service)
    OpenMenu('EnableClassMenu', 'Class', service)
    OpenMenu('EnableBirthMenu', 'BirthSign', service)
    OpenMenu('EnableStatReviewMenu', 'Review', service)

    for _, menu in ipairs({'Inventory', 'Magic', 'Map', 'Stats'}) do
        service:RegisterCommand('Enable' .. menu .. 'Menu', function(context)
            context:SetProfile(menu .. 'MenuEnabled', true)
        end)
    end

    service:RegisterCommand('Say', function(context, file, subtitle)
        context:Prompt('Voice', subtitle, file)
    end)

    service:RegisterCommand('AddTopic', function(context, topic)
        context:AddTopic(topic)
    end)

    service:RegisterCommand('EnableRest', function(context)
        context:SetProfile('RestEnabled', true)
    end)

    service:RegisterCommand('Journal', function(context, id, index)
        if index > context:GetJournal(id) then
            context:SetJournal(id, index)
            context:Prompt('Message', '#{sJournalEntry}')
        end
    end)

    service:RegisterCommand('SetJournalIndex', function(context, id, index)
        context:SetJournal(id, index)
    end)

    service:RegisterCommand('AddItem', function(context, id, count)
        context:ChangeItems(id, math.abs(count))
    end)

    service:RegisterCommand('RemoveItem', function(context, id, count)
        context:ChangeItems(id, -math.abs(count))
    end)
end
