local Services = Numidium.Services
local Save = Services.SaveService
local Network = Services.NetworkService
local Localize = Services.L10NService.GetContext('LuaV2Title')
local Browser = require('scripts.numidium-v2.oblivion.ui.save_browser')
local Artwork = require('scripts.numidium-v2.oblivion.ui.components.artwork')
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')
local Saves = {}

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

local function Play(menu, slot, title, back)
    if not slot then
        menu:Prompt(Localize('SaveNotFound'))
        return
    end

    local function Start()
        local ok, reason = Save:PlayWorld(slot.WorldId, slot.CharacterId, slot.Id)

        if not ok then
            menu:Prompt(Localize(reason), nil, back)
        elseif title then
            title:BeginSession('Loading')
        end
    end

    if title then
        Start()
    else
        menu:Prompt(Localize('LoadSnapshotPrompt'), Localize('Load'), Start, nil, back)
    end
end

local function GetBrowser(menu)
    if not menu.SaveBrowser then
        menu.SaveBrowser = Browser.new(menu)
    end
    return menu.SaveBrowser
end

function Saves.Load(menu, title)
    local worlds = Save:GetWorlds()
    if #worlds == 0 then
        menu:Prompt(Localize('NoSavedGames'))
        return
    end

    local browser = GetBrowser(menu)
    local active = Network:GetWorldId()
    local initial = worlds[1]

    for _, world in worlds do
        if world.Id == active then
            initial = world
        end
    end

    browser.Saving = false
    browser.Worlds = worlds
    browser.SelectWorld = function(world, offset)
        local character = Profile(world)
        local slots = if character then Save:GetSnapshots(world.Id, character.Id) else {}

        if character and (title or world.Id ~= active) then
            table.insert(slots, 1, character.Current)
        end

        browser.Slots = slots
        browser:Open(world, offset)
    end
    browser.Accept = function(slot)
        Play(menu, slot, title, function() browser:Open(browser.World, browser.Offset) end)
    end
    browser.SelectWorld(initial)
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
    if not Save:CanSnapshot() then
        menu:Prompt(Localize('SaveGameDenied'))
        return
    end

    local id = Network:GetWorldId()
    local browser = GetBrowser(menu)

    browser.Saving = true
    browser.SelectWorld = function(world, offset)
        browser.Slots = {{Description = Localize('NewSave')}}
        for _, slot in Save:GetSnapshots(id, Network:GetCharacterId()) do
            if slot.Kind == 'Manual' then
                table.insert(browser.Slots, slot)
            end
        end
        browser:Open(world, offset)
    end
    browser.Accept = function(slot)
        local action = if slot.Id then 'OverwriteSave' else 'Save'
        local function Back()
            browser:Open(browser.World, browser.Offset)
        end

        menu:Prompt(Localize('SaveName'), Localize(action), function(name) Write(menu, name, slot.Id) end, {
            Default = if slot.Id then slot.Description else '',
            Validate = function(text) return #text <= 256 and text:find('%S') ~= nil end,
            Invalid = 'EmptySaveNameError',
        }, Back)
    end
    for _, world in Save:GetWorlds() do
        if world.Id == id then
            browser.SelectWorld(world)
            return
        end
    end
    browser.SelectWorld({Name = Localize('SaveGame'), Status = ''})
end

function Saves.MountNotice()
    local run = Services.RunService
    local notice = Numidium.UI.TextLabel.new()
    local remaining = 0
    local inWorld = false
    local lastWidth, lastHeight

    notice.Name = 'AutosaveNotice'
    notice.Text = Localize('Autosaving')
    notice.TextAlignH = Numidium.Enum.Alignment.Start
    notice.TextAlignV = Numidium.Enum.Alignment.Center
    notice.TextColor = Theme.Highlight
    notice.Font = 'Oblivion.Shadowed'
    notice.Visible = false
    notice.ZIndex = 6
    notice.Parent = Numidium.UI.Root

    run.WorldEntered:Connect(function() inWorld = true end)
    run.WorldLeft:Connect(function()
        inWorld = false
        remaining = 0
        notice.Visible = false
    end)
    run.PreRender:Connect(function(dt)
        if not inWorld then
            return
        end
        if Save:IsAutosaving() then
            remaining = 1.5
        elseif remaining > 0 then
            remaining = math.max(0, remaining - dt)
        else
            return
        end

        local width, height = Numidium.UI.GetViewportSize()
        if width ~= lastWidth or height ~= lastHeight then
            local scale = math.min(width / 1280, height / 960)
            notice.TextSize = math.max(1, math.round(32 * scale))
            Artwork.Place(notice, 30 * scale, 22 * scale, width - 60 * scale, 48 * scale)
            lastWidth, lastHeight = width, height
        end
        if notice.Visible ~= (remaining > 0) then
            notice.Visible = remaining > 0
        end
    end)
    return notice
end

function Saves.Bind(title)
    local actions = title.Actions.ByName

    actions.Continue.Activated:Connect(function() Play(title.Menu, title.Latest, title) end)
    actions.Load.Activated:Connect(function() Saves.Load(title.Menu, title) end)
end

function Saves.Refresh(title)
    local worlds = Save:GetWorlds()
    title.Latest = Saves.Latest(worlds)

    for key, enabled in {Continue = title.Latest ~= nil, Load = #worlds > 0} do
        local button = title.Actions.ByName[key]

        button.SetEnabled(enabled)
        button.Root.Selectable = enabled
    end
end

return table.freeze(Saves)
