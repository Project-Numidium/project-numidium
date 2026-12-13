local ui = OpenMW.UI
local theme = ui.Morrowind
local services = OpenMW.Services
local saves = services.SaveService
local text = services.L10NService.GetContext('OMWEngine')
local interface = services.L10NService.GetContext('Interface')
local title = services.L10NService.GetContext('LuaV2Title')
local calendar = services.L10NService.GetContext('Calendar')
local layout = ui.LayoutVector.new
local center = OpenMW.Enum.Alignment.Center
local start = OpenMW.Enum.Alignment.Start
local axis = OpenMW.Enum.DominantAxis
local flow = require('scripts.omw-v2.ui.layout')
local pixels, fraction = ui.GridTrack.Pixels, ui.GridTrack.Fraction
local rowHeight = theme.ListItem.GetHeight()

local function formatPlayTime(value)
    local seconds = math.floor(math.max(0, value))
    local hours, minutes = math.floor(seconds / 3600), math.floor(seconds / 60) % 60
    local parts = {}
    if hours > 0 then table.insert(parts, interface('DurationHour', {hours = hours})) end
    if minutes > 0 then table.insert(parts, interface('DurationMinute', {minutes = minutes})) end
    table.insert(parts, interface('DurationSecond', {seconds = seconds % 60}))
    return table.concat(parts)
end

local function newLayout(content)
    local shell = flow.Grid(content, {fraction(1)},
        {pixels(24), pixels(8), fraction(1), pixels(8), pixels(24)}, ui.Insets.new(8, 6, 8, 6))
    local header = flow.Grid(shell, {fraction(1)}, {fraction(1)})
    header.GridRow = 1
    local body = flow.Grid(shell, {fraction(.54), fraction(.46)}, {fraction(1)})
    body.GridRow = 3
    body.GridColumnGap = 8
    local footer = flow.Row(shell, 8)
    footer.Name = 'Footer'
    footer.GridRow = 5
    footer.FlexAlignItems = center
    return header, body, footer
end

local function newPreview(content)
    local details = flow.Column(content, 4, ui.Insets.new(0, 0, 0, 6))
    details.GridColumn = 2
    local preview = theme.Box.new(details, layout(1, 0, .5, 19))
    preview.Name = 'SavePreview'
    local screenshotArea = flow.Grid(preview, {fraction(1)}, {fraction(1)}, ui.Insets.new(3, 3, 3, 3))
    local image = ui.ImageLabel.new()
    image.Name = 'SaveScreenshot'
    image.GridAlignSelf, image.GridJustifySelf = center, center
    image.Parent = screenshotArea
    image.Visible = false
    local noImage = theme.Label.new(screenshotArea, title('NoSavePreview'))
    noImage.TextAlignH, noImage.TextAlignV = center, center
    noImage.Visible = false
    local info = theme.Label.new(details, '', layout(1, 0, 0, 0), nil, 'SaveDetails')
    info.FlexGrow = 1
    info.TextAlignV = start

    local width, height
    local function fitScreenshot()
        if not image.Visible then return end
        local bounds = preview.AbsoluteSize
        local w, h = math.max(0, bounds.X - 6), math.max(0, bounds.Y - 6)
        if w == width and h == height then return end
        width, height = w, h
        image.DominantAxis = if w >= h * image.AspectRatio then axis.Y else axis.X
        image.Size = layout(0, w, 0, h)
    end
    services.RunService.PreRender:Connect(fitScreenshot, image)

    return function(slot, playerName)
        local screenshot = if slot and slot.HasScreenshot then saves:GetScreenshot(slot.Handle) else nil
        image.Source = screenshot
        image.Visible = screenshot ~= nil
        noImage.Visible = slot ~= nil and screenshot == nil
        if screenshot then
            image.AspectRatio = screenshot.Width / screenshot.Height
            width, height = nil, nil
            fitScreenshot()
        end

        local details = {}
        if slot then
            local metadata = slot.Metadata
            if metadata.CellName then table.insert(details, metadata.CellName) end
            if metadata.PlayerName and metadata.PlayerName ~= playerName then table.insert(details, metadata.PlayerName) end
            if metadata.Level then table.insert(details, text('Level') .. ' ' .. metadata.Level) end
            if metadata.CurrentDay then table.insert(details, calendar('day') .. ' ' .. metadata.CurrentDay) end
            if metadata.MaximumHealth then
                table.insert(details, string.format('%s %d/%d', text('Health'), math.floor(metadata.Health),
                    math.floor(metadata.MaximumHealth)))
            end
            if metadata.InGameDate then table.insert(details, metadata.InGameDate) end
            if metadata.TimePlayed and metadata.TimePlayed > 0 then
                table.insert(details, text('TimePlayed') .. ': ' .. formatPlayTime(metadata.TimePlayed))
            end
            if slot.TimestampText then table.insert(details, slot.TimestampText) end
        end
        info.Text = table.concat(details, '\n')
    end
end

local function newList(content, options)
    local list = theme.Box.new(content)
    list.Name = 'SaveList'
    list.GridColumn = 1
    local scroll = theme.ScrollPanel.new({WheelStep = rowHeight * 3})
    scroll.Root.Parent = flow.Grid(list, {fraction(1)}, {fraction(1)}, ui.Insets.new(4, 4, 4, 4))
    local column = flow.Column(scroll.Content)
    local emptyHost = flow.Grid(list, {fraction(1)}, {pixels(24)}, ui.Insets.new(8, 8, 8, 0))
    local empty = theme.Label.new(emptyHost, title('NoSavedGames'), nil, nil, 'NoSavedGames')
    local rows, slots, selected = {}, {}, nil

    local function select(index)
        if selected == index then return end
        selected = index
        for i, row in rows do row.SetSelected(i == index) end
        options.OnSelect(slots[index], index)
    end

    local function focus(index)
        if rows[index] then
            scroll.Reveal(rows[index].Root)
            rows[index].Root:Focus()
        end
    end

    local function setSlots(entries, initial)
        for _, row in rows do row.Root:Destroy() end
        table.clear(rows)
        slots = entries
        scroll.Content.Size = layout(1, 0, 0, #slots * rowHeight)
        scroll.SetPosition(0, 0)
        empty.Visible = #slots == 0
        for i, slot in slots do
            local row = theme.ListItem.new()
            row.Root.Name = 'SaveRow' .. i
            row.Root.Size = layout(1, 0, 0, rowHeight)
            row.Root.Parent = column
            row.Label.Text = slot.Description
            rows[i] = row
            scroll.RevealOnFocus(row.Root)
            row.Root.SelectionGained:Connect(function() select(i) end)
            row.Activated:Connect(function(event)
                select(i)
                if options.OnAccept and ((event.Clicks or 0) >= 2 or event.ScanCodeName == 'Return'
                    or event.ScanCodeName == 'Keypad Enter' or event.ButtonName == 'a') then
                    options.OnAccept()
                end
            end)
            local function key(event)
                if event.ScanCodeName == 'Up' then focus(i - 1) end
                if event.ScanCodeName == 'Down' then focus(i + 1) end
            end
            row.Root.KeyDown:Connect(function(event)
                if event.ScanCodeName == 'Delete' and options.OnDelete then options.OnDelete() else key(event) end
            end)
            row.Root.KeyRepeated:Connect(key)
            row.Root.GamepadButtonDown:Connect(function(event)
                if event.ButtonName == 'dpup' then focus(i - 1) end
                if event.ButtonName == 'dpdown' then focus(i + 1) end
            end)
        end
        selected = nil
        if rows[initial] then
            select(initial)
            focus(initial)
        else
            options.OnSelect(nil, nil)
        end
    end

    return table.freeze({
        Root = list,
        Select = select,
        SetSlots = setSlots,
        GetSelected = function() return slots[selected], selected end,
        GetSelectedWidget = function() return rows[selected] and rows[selected].Root end,
    })
end

return table.freeze({newLayout = newLayout, newList = newList, newPreview = newPreview})
