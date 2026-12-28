local Services = Numidium.Services
local Save = Services.SaveService
local Network = Services.NetworkService
local Localize = Services.L10NService.GetContext('LuaV2Title')
local Saves = {}

function Saves.IsGame(world)
    for _, file in world.Files do
        if string.lower(file) == 'oblivion.esm' then
            return true
        end
    end

    return false
end

function Saves.List()
    local worlds = {}

    for _, world in Save:GetWorlds() do
        if Saves.IsGame(world) then
            table.insert(worlds, world)
        end
    end

    return worlds
end

local function Profile(world)
    if world.Status ~= '' then
        return nil
    end

    local ok, characters = pcall(Save.GetWorldCharacters, Save, world.Id)
    return if ok then characters[1] else nil
end

function Saves.Latest(worlds)
    for _, world in worlds do
        local character = Profile(world)
        if character then
            return character.Current
        end
    end

    return nil
end

local function Play(menu, slot, title)
    if not slot then
        menu:Prompt(Localize('SaveNotFound'))
        return
    end

    local function Start()
        local ok, reason = Save:PlayWorld(slot.WorldId, slot.CharacterId, slot.Id)

        if not ok then
            menu:Prompt(Localize(reason))
        elseif title then
            title:BeginSession('Loading')
        end
    end

    if title then
        Start()
    else
        menu:Prompt(Localize('LoadSnapshotPrompt'), Localize('Load'), Start)
    end
end

local function Description(slot)
    return (slot.Description or Localize('LatestWorld')) .. '   ' .. (slot.TimestampText or '')
end

function Saves.Load(menu, title)
    local rows = {}

    for _, world in Saves.List() do
        local function Open()
            if world.Status ~= '' then
                menu:Prompt(Localize('MPContentMismatch'))
                return
            end

            local character = Profile(world)
            if not character then
                menu:Prompt(Localize('SaveNotFound'))
                return
            end

            local slots = {}
            if title or world.Id ~= Network:GetWorldId() then
                table.insert(slots, {Text = Localize('LatestWorld'), Select = function() Play(menu, character.Current, title) end})
            end

            for _, slot in Save:GetSnapshots(world.Id, character.Id) do
                table.insert(slots, {Text = Description(slot), Select = function() Play(menu, slot, title) end})
            end

            menu:Show(world.Name, slots, function() Saves.Load(menu, title) end)
        end

        table.insert(rows, {Text = world.Name .. '   ' .. (world.LastPlayedText or ''), Select = Open})
    end

    if #rows == 0 then
        menu:Prompt(Localize('NoSavedGames'))
    else
        menu:Show(Localize('LoadGame'), rows)
    end
end

local function Write(menu, name, id)
    local request, reason = Save:SaveSnapshot(name, 'Manual', id)

    if not request then
        menu:Prompt(Localize(reason))
        return
    end

    request.Completed:Connect(function(result)
        if menu.Owner.Root.Visible and not menu.Owner.Modal.Root.Visible then
            menu:Prompt(Localize(result))
        end
    end)
end

function Saves.Save(menu)
    local function Create()
        menu:Prompt(Localize('SaveName'), Localize('Save'), function(name) Write(menu, name) end, {
            Default = Localize('NewSave'),
            Validate = function(text) return #text <= 256 and text:find('%S') ~= nil end,
            Invalid = 'EmptySaveNameError',
        })
    end

    if not Save:CanSnapshot() then
        menu:Prompt(Localize('SaveGameDenied'))
        return
    end

    local rows = {{Text = Localize('NewSave'), Select = Create}}

    for _, slot in Save:GetSnapshots(Network:GetWorldId(), Network:GetCharacterId()) do
        if slot.Kind == 'Manual' then
            local function Replace()
                menu:Prompt(Description(slot), Localize('OverwriteSave'), function()
                    Write(menu, slot.Description, slot.Id)
                end)
            end

            table.insert(rows, {Text = Description(slot), Select = Replace})
        end
    end

    menu:Show(Localize('SaveGame'), rows)
end

function Saves.Bind(title)
    local actions = title.Actions.ByName

    actions.Continue.Activated:Connect(function() Play(title.Menu, title.Latest, title) end)
    actions.Load.Activated:Connect(function() Saves.Load(title.Menu, title) end)
end

function Saves.Refresh(title)
    local worlds = Saves.List()
    title.Latest = Saves.Latest(worlds)

    for key, enabled in {Continue = title.Latest ~= nil, Load = #worlds > 0} do
        local button = title.Actions.ByName[key]

        button.SetEnabled(enabled)
        button.Root.Selectable = enabled
    end
end

return table.freeze(Saves)
