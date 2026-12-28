local Services = Numidium.Services
local Network = Services.NetworkService
local Localize = Services.L10NService.GetContext('LuaV2Title')
local Session = require('scripts.numidium-v2.oblivion.session')
local Saves = require('scripts.numidium-v2.oblivion.ui.saves')

local Multiplayer = {}

local function Port(menu, accept)
    menu:Prompt(Localize('MPPort'), Localize('Dismiss'), function(value) accept(tonumber(value)) end, {
        Default = '25565',
        Invalid = 'MPInvalidPort',
        Validate = function(text)
            return text:match('^%d+$') ~= nil and tonumber(text) >= 1 and tonumber(text) <= 65535
        end,
    })
end

local function Cancel(title)
    if title.StartingGame == 'Multiplayer' then
        title.StartingGame = 'Cancelling'
        Network:Disconnect()
    end
end

local function Request(title, message, method, ...)
    title.StartingGame = 'Multiplayer'
    local ok, reason = pcall(method, Network, ...)

    if ok then
        title.Menu:Show(Localize(message), {}, function() Cancel(title) end)
    else
        Network:Disconnect()
        title:RestoreTitle(reason)
    end
end

local function Join(title)
    local menu = title.Menu

    menu:Prompt(Localize('MPAddress'), Localize('Dismiss'), function(address)
        Port(menu, function(port)
            local localHost = address == 'localhost' or address == '127.0.0.1' or address == '::1'

            menu:Prompt(Localize(if localHost then 'MPLocalInvite' else 'MPInvite'), Localize('MPJoin'), function(code)
                Request(title, 'MPChecking', Network.Join, address, port, true, code:lower())
            end, {
                Masked = true,
                Invalid = 'MPInvalidInvite',
                Validate = function(code)
                    return localHost and code == '' or #code == 96 and code:match('^%x+$') ~= nil
                end,
            })
        end)
    end, {
        Default = '127.0.0.1',
        Invalid = 'MPInvalidAddress',
        Validate = function(address) return Network:IsValidAddress(address) end,
    })
end

local function Host(title, world, name)
    local menu = title.Menu
    local cell = if world then world.StartingCell else Session.StartingCell
    local copy = world ~= nil and world.IsPrivate
    local addresses = {}

    local function Add(address, label)
        local function Listen()
            Port(menu, function(port)
                Request(title, 'MPChecking', Network.Host, port, cell, world and world.Id, true, address, name, copy)
            end)
        end

        table.insert(addresses, {Text = label, Select = Listen})
    end

    Add('127.0.0.1', Localize('MPLocalOnly'))
    for _, address in Network:GetListenAddresses() do
        if address ~= '127.0.0.1' then
            Add(address, address)
        end
    end
    Add('0.0.0.0', Localize('MPAll'))
    menu:Show(Localize('MPListen'), addresses)
end

local function Worlds(title)
    local function Name(world)
        local default = if world then world.Name .. Localize('MPCopySuffix') else Localize('MPNewWorld')
        local message = Localize('MPWorldName')

        if world then
            message ..= '\n' .. Localize('MPCopyHint')
        end

        title.Menu:Prompt(message, Localize('Dismiss'), function(name) Host(title, world, name) end,
            {Default = default, Validate = title.ValidName})
    end

    local rows = {{Text = Localize('MPNewWorld'), Select = function() Name(nil) end}}
    for _, world in Network:GetWorlds() do
        if Saves.IsGame(world) and world.Status == '' then
            local function Choose()
                if world.IsPrivate then
                    Name(world)
                else
                    Host(title, world, world.Name)
                end
            end

            local prefix = if world.IsPrivate then Localize('MPHostCopy') .. '   ' else ''
            table.insert(rows, {Text = prefix .. world.Name, Select = Choose})
        end
    end

    title.Menu:Show(Localize('MPHostGame'), rows)
end

local function Roster(title, rejected)
    if title.StartingGame ~= 'Multiplayer' then
        return
    end

    local menu = title.Menu
    menu:Close()
    local characters, canCreate = Network:GetCharacters()
    local rows = {}

    for _, character in characters do
        local function Play()
            Request(title, 'MPEntering', Network.SelectCharacter, character.Id)
        end

        table.insert(rows, {Text = character.Name, Select = Play})
    end

    if canCreate then
        local function Create()
            menu:Prompt(Localize('MPName'), Localize('MPCreatePlay'), function(name)
                Request(title, 'MPEntering', Network.CreateCharacter, name)
            end, {Validate = title.ValidName}, function() Roster(title) end)
        end

        table.insert(rows, {Text = Localize('MPNewCharacter'), Select = Create})
    end

    menu:Show(Localize(if rejected then 'MPRejected' else 'MPChoose'), rows, function() Cancel(title) end)
end

function Multiplayer.Bind(title)
    local button = title.Actions.ByName.Multiplayer

    button.SetEnabled(true)
    button.Root.Selectable = true
    button.Activated:Connect(function()
        title.Menu:Show(Localize('Multiplayer'), {
            {Text = Localize('MPHostGame'), Select = function() Worlds(title) end},
            {Text = Localize('MPJoinGame'), Select = function() Join(title) end},
        })
    end)

    Network.CharactersReady:Connect(function() Roster(title) end)
    Network.CharacterRejected:Connect(function() Roster(title, true) end)
    Network.Connected:Connect(function()
        if title.StartingGame == 'Multiplayer' then
            title.Menu:Close()
            title:BeginSession('Entering')
            Network:EnterWorld()
        end
    end)
end

function Multiplayer.Info(menu)
    local info = Network:GetSessionInfo()
    if not info then
        return
    end

    local rows = {}
    if info.IsHost and Network:GetInviteCode() then
        local function Copy()
            menu:Prompt(Localize(if Network:CopyInviteCode() then 'MPCopied' else 'MPInvalidInvite'))
        end

        table.insert(rows, {Text = Localize('MPCopyInvite'), Select = Copy})
    end

    local function Players()
        local names = {}

        for _, player in info.Players do
            table.insert(names, player.Name .. (if player.IsLocal then ' ' .. Localize('MPYou') else ''))
        end

        menu:Prompt(table.concat(names, '\n'))
    end

    table.insert(rows, {Text = Localize('MPPlayers') .. '   ' .. #info.Players, Select = Players})
    menu:Show(info.Name .. '   ' .. info.Address .. '   ' .. info.Port, rows)
end

return table.freeze(Multiplayer)
