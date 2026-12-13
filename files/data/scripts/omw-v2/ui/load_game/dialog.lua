local ui = OpenMW.UI
local theme = ui.Morrowind
local services = OpenMW.Services
local saves = services.SaveService
local menu = services.MenuService
local text = services.L10NService.GetContext('OMWEngine')
local interface = services.L10NService.GetContext('Interface')
local title = services.L10NService.GetContext('LuaV2Title')
local layout = ui.LayoutVector.new
local panes = require('scripts.omw-v2.ui.save_games.panes')
local controls = require('scripts.omw-v2.ui.save_games.controls')

local function new(parent, onClose)
    local window = theme.TitledWindow.new(title('LoadGame'), {
        InitialWidth = 680, InitialHeight = 470, MinimumWidth = 500, MinimumHeight = 365, ViewportMargin = 12,
    })
    local root = window.Root
    root.Name = 'LoadGameDialog'
    root.ZIndex = 4
    root.Parent = parent
    local content = root:FindFirstDescendantByName('InnerContent')
    local header, body, footer = panes.newLayout(content)
    local setPreview = panes.newPreview(body)
    local remove = controls.button('DeleteSave', text('DeleteGame'), 124, footer)
    local space = ui.Frame.new()
    space.Size = layout(0, 0, 0, 0)
    space.FlexGrow = 1
    space.Parent = footer
    local load = controls.button('ConfirmLoad', interface('OK'), 56, footer)
    local cancel = controls.button('CancelLoad', interface('Cancel'), 74, footer)
    local modal = controls.confirmation(window, content)

    local closed = false
    local dropdown, picker, pickerHost, list
    local characters, characterIndex
    local refreshCharacters

    local function close(restoreFocus)
        if closed then return end
        closed = true
        menu.SetMenuOverlayOpen(false)
        root:Destroy()
        if onClose then onClose(restoreFocus ~= false) end
    end

    local function deleteSelected()
        local slot, index = list.GetSelected()
        if not slot then return end
        local character = characters[characterIndex].Handle
        modal.Open(text('DeleteGameConfirmation'), function()
            local ok, reason = saves:Delete(slot.Handle)
            refreshCharacters(character, index)
            if not ok then modal.Open(title(reason), nil, cancel.Root) end
        end, list.GetSelectedWidget())
    end

    local function loadSelected()
        local slot = list.GetSelected()
        if not slot then return end
        local function request()
            local ok, reason = saves:Load(slot.Handle)
            if ok then close(false) else modal.Open(title(reason), nil, cancel.Root) end
        end
        if menu.IsGameRunning() then
            modal.Open(text('LoadGameConfirmation'), request, list.GetSelectedWidget())
        else
            request()
        end
    end

    list = panes.newList(body, {
        OnAccept = loadSelected,
        OnDelete = deleteSelected,
        OnSelect = function(slot)
            load.SetEnabled(slot ~= nil)
            remove.SetEnabled(slot ~= nil)
            local character = characters[characterIndex]
            setPreview(slot, character and character.PlayerName)
        end,
    })
    cancel.Activated:Connect(function() close() end)
    load.Activated:Connect(loadSelected)
    remove.Activated:Connect(deleteSelected)

    local function selectCharacter(index, initialSlot)
        characterIndex = index
        local character = characters[index]
        local slots = if character then saves:GetSaves(character.Handle) else {}
        list.SetSlots(slots, math.min(initialSlot or 1, #slots))
        if #slots == 0 then cancel.Root:Focus() end
    end

    refreshCharacters = function(previous, initialSlot)
        if pickerHost then
            picker.Root:Destroy()
            pickerHost:Destroy()
        end
        pickerHost = ui.Frame.new()
        pickerHost.Size = layout(1, 0, 1, 0)
        pickerHost.ZIndex = 2
        pickerHost.Parent = content
        dropdown = theme.Dropdown.new(pickerHost, function(open)
            local hasSlot = list.GetSelected() ~= nil
            list.Root.Enabled, load.Root.Enabled, remove.Root.Enabled, cancel.Root.Enabled
                = not open, not open and hasSlot, not open and hasSlot, not open
        end)
        local preferred
        characters, preferred = saves:GetCharacters()
        local choices = {}
        local selected = math.min(characterIndex or 1, #characters)
        local wanted = previous or preferred
        for i, character in characters do
            local name = character.PlayerName
            if character.Level then
                local class = if character.ClassName and character.ClassName ~= '' then ' ' .. character.ClassName else ''
                name = string.format('%s (%s %s%s)', name, text('Level'), tostring(character.Level), class)
            end
            choices[i] = {Name = 'Character' .. i, Value = i, Label = name}
            if character.Handle == wanted then selected = i end
        end
        picker = dropdown.Add({
            Name = 'CharacterPicker', Parent = header, Choices = choices, Size = layout(1, 0, 0, 24),
            Select = function(index)
                picker.SetValue(index)
                selectCharacter(index)
            end,
        })
        picker.SetValue(selected, text('SelectCharacter'))
        selectCharacter(selected, initialSlot)
    end

    window.FitViewport()
    refreshCharacters()
    menu.SetMenuOverlayOpen(true)
    return table.freeze({
        Close = close,
        Back = function()
            if modal.Close() or dropdown.Close(true) then return end
            close()
        end,
        OpenCharacterPicker = function()
            if not modal.IsOpen() then picker.Open() end
        end,
    })
end

return table.freeze({new = new})
