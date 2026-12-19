local Services = Numidium.Services
local Network = Services.NetworkService
local MenuService = Services.MenuService

local Multiplayer = {}
Multiplayer.__index = Multiplayer

function Multiplayer.new(title)
    local self = setmetatable({}, Multiplayer)
    self.Title = title
    self.StartingCell = title.StartingCell

    title.Actions.Multiplayer.Activated:Connect(function() self:Open() end)
    Network.CharactersReady:Connect(function() self:OnRoster() end)
    Network.CharacterRejected:Connect(function() self:OnRejection() end)
    Network.Connected:Connect(function() self:OnConnected() end)
    Services.RunService.PreRender:Connect(function(dt) self:Update(dt) end)

    return self
end

function Multiplayer:Open()
    if not self.View then
        self.View = self.Title.Dialogs.CreateMultiplayer(self)
        self.View.Root.Parent = self.Title.Root
    end

    self.Title.Actions.Root.Visible = false
    self.View.Root.Visible = true
    self.View.Join.Address:Focus()
end

function Multiplayer:Close()
    self.View:Destroy()
    self.View = nil
    self.State = nil
    self.Rejoining = nil
    self.Character = nil
    self.PendingError = nil
    self.Title.Actions.Root.Visible = true
    self.Title.Actions.Multiplayer.Root:Focus()
end

function Multiplayer:Start(method, ...)
    if self.State then
        return
    end

    self.State = 'Connecting'
    self.View:Busy('MPChecking')

    local success = pcall(method, Network, ...)

    if not success then
        self.State = nil
        self.View:Failed('Unknown')
    end
end

function Multiplayer:Host(address, port, world, name, portableCharacters)
    local cell = if world then world.StartingCell else self.StartingCell
    local copy = world ~= nil and world.IsPrivate
    local title = if world and not copy then world.Name else name

    self:Start(Network.Host, port, cell, world and world.Id, true, address, title, copy, portableCharacters)
end

function Multiplayer:Join(address, port, invite)
    self:Start(Network.Join, address, port, true, invite)
end

function Multiplayer:Reconnect()
    self.Rejoining = self.Character
    self.View.Join:Submit()
end

function Multiplayer:OnRoster()
    if self.State ~= 'Connecting' then
        return
    end

    self.State = 'Choosing'
    self.Remaining = 120
    local previous = self.Rejoining
    self.Rejoining = nil

    if previous then
        for _, character in Network:GetCharacters() do
            if character.Id == previous and not character.IsPortable then
                self:Play(previous)
                return
            end
        end
    end

    self.View:ChooseCharacter()
end

function Multiplayer:Play(id)
    if self.State ~= 'Choosing' then
        return
    end

    self.State = 'Selecting'
    self.Name = nil
    self.View:Busy('MPEntering')
    Network:SelectCharacter(id)
end

function Multiplayer:Create(name)
    if self.State ~= 'Choosing' then
        return
    end

    self.State = 'Selecting'
    self.Name = name
    self.View:Busy('MPEntering')
    Network:CreateCharacter(name)
end

function Multiplayer:OnRejection()
    if self.State ~= 'Selecting' then
        return
    end

    self.State = 'Choosing'
    self.View.Dialogs:Close()

    if not self.View.Picker then
        self.View:ChooseCharacter()
    end

    self.View.Picker:Reject(self.Name)
end

function Multiplayer:OnConnected()
    if self.State ~= 'Selecting' then
        return
    end

    self.Character = Network:GetCharacterId()
    self.State = 'Playing'
    self.View.Dialogs:Close()
    self.View.Root.Visible = false
    self.Title.StartingGame = true
    MenuService.StopMusic()
    Network:EnterWorld()
end

function Multiplayer:Cancel()
    if not self.State or self.State == 'Cancelling' then
        return
    end

    self.State = 'Cancelling'
    Network:Disconnect()
end

function Multiplayer:OnDisconnect(reason)
    if not self.View or not self.State then
        return false
    end

    local state = self.State
    self.State = nil
    self.Title.StartingGame = false
    self.Rejoining = nil

    if state == 'Cancelling' then
        self.View:ReturnToForm()
    elseif state == 'Playing' and reason == 'Disconnected by client' then
        self:Close()
    else
        self.PendingError = {Code = Network:GetFailureCode(), Lost = state == 'Playing'}
    end

    return true
end

function Multiplayer:Update(dt)
    if not self.View or not self.Title.Root.Visible then
        return
    end

    if self.PendingError then
        local failure = self.PendingError
        self.PendingError = nil
        self.Title.Actions.Root.Visible = false
        self.View:Failed(failure.Code, failure.Lost)
    end

    if self.State == 'Choosing' and self.View.Picker then
        self.Remaining = math.max(0, self.Remaining - dt)
        self.View.Picker:UpdateTimeout(math.ceil(self.Remaining))
    end
end

return table.freeze(Multiplayer)
