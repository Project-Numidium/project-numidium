local ui = OpenMW.UI
local theme = ui.Morrowind
local services = OpenMW.Services
local actions = services.InputActionService
local settings = services.SettingsService.Input
local text = services.L10NService.GetContext('OMWEngine')
local interface = services.L10NService.GetContext('Interface')
local alignment = OpenMW.Enum.Alignment
local layout = ui.LayoutVector.new
local rowHeight = theme.ListItem.GetHeight()

local label = theme.Label.new
local flow = require('scripts.omw-v2.ui.layout')
local pixels, fraction = ui.GridTrack.Pixels, ui.GridTrack.Fraction

local function new(parent, confirm, showCapture, hideCapture)
    local root = ui.Frame.new()
    root.Name = 'ControlsPage'
    root.Size = layout(1, 0, 1, 0)
    root.Parent = parent
    local activeSet = 'KeyboardMouse'
    local capture
    local function closeCapture()
        if not capture then return false end
        capture:Cancel()
        capture = nil
        hideCapture()
        return true
    end

    local function button(name, caption, parent, size)
        local item = theme.Button.new()
        item.Root.Name = name
        item.Root.Size = size
        item.Root.Parent = parent
        item.Label.Text = caption
        return item
    end

    local columns = flow.Grid(root, {fraction(.65), fraction(.35)}, {fraction(1)})
    local main = flow.Grid(columns, {fraction(1)}, {pixels(24), pixels(8), fraction(1), pixels(8), pixels(24)},
        ui.Insets.new(8, 6, 4, 10))
    main.GridColumn = 1
    local header = flow.Grid(main, {fraction(.34), fraction(.31)}, {fraction(1)})
    header.GridColumnGap = 6
    header.GridRow = 1
    local switches = {
        KeyboardMouse = button('KeyboardMouseTab', text('MouseAndKeyboard'), header, layout(1, 0, 1, 0)),
        Controller = button('ControllerTab', text('Controller'), header, layout(1, 0, 1, 0)),
    }
    local list = theme.Box.new()
    list.Name = 'Bindings'
    list.GridRow = 3
    list.Parent = main
    local view = theme.ScrollPanel.new({WheelStep = rowHeight * 3})
    local listBody = flow.Grid(list, {fraction(1)}, {fraction(1)}, ui.Insets.new(4, 4, 4, 4))
    view.Root.Parent = listBody

    local side = flow.Grid(columns, {fraction(1)},
        {pixels(24), pixels(6), pixels(24), pixels(6), pixels(24), pixels(14), pixels(22), pixels(4), pixels(18)},
        ui.Insets.new(4, 12, 8, 0))
    side.GridColumn = 2

    local sets = {}

    local function updateBinding(id, set)
        local item = sets[set].Buttons[id]
        if not item then return end
        local binding = actions:GetBinding(id, set)
        item.Label.Text = if binding then binding.DisplayName else interface('None')
    end

    for _, set in {'KeyboardMouse', 'Controller'} do
        local entries = actions:GetBindableActions(set)
        local frame = flow.Column(view.Content)
        frame.Name = set .. 'Bindings'
        frame.Size = layout(1, 0, 0, #entries * rowHeight)
        frame.Visible = set == activeSet
        local group = {Frame = frame, Offset = 0, Buttons = {}, Rows = {}}
        sets[set] = group
        for i, action in entries do
            local row = theme.ListItem.new(action.DisplayName)
            row.Root.Name = action.Id
            row.Root.Size = layout(1, 0, 0, rowHeight)
            row.Root.Parent = frame
            group.Buttons[action.Id], group.Rows[i] = row, row.Root
            updateBinding(action.Id, set)
            view.RevealOnFocus(row.Root)
            local function move(step)
                local target = group.Rows[i + step]
                if target then target:Focus() end
            end
            local function key(event)
                if event.ScanCodeName == 'Up' then move(-1) end
                if event.ScanCodeName == 'Down' then move(1) end
            end
            row.Root.KeyDown:Connect(key)
            row.Root.KeyRepeated:Connect(key)
            row.Root.GamepadButtonDown:Connect(function(event)
                if event.ButtonName == 'dpup' then move(-1) end
                if event.ButtonName == 'dpdown' then move(1) end
            end)
            row.Activated:Connect(function()
                if capture then return end
                local session = actions:BeginRebind(action.Id, set)
                capture = session
                showCapture(row.Root)
                session.Finished:Connect(function(result)
                    if capture ~= session then return end
                    capture = nil
                    hideCapture()
                    if result == 'Applied' then actions:SaveBindings() end
                end, root)
            end)
        end
    end
    view.Content.Size = sets[activeSet].Frame.Size
    actions.BindingChanged:Connect(updateBinding, root)

    for set, item in switches do
        item.SetSelected(set == activeSet)
        item.Activated:Connect(function()
            local _, offset = view.GetPosition()
            sets[activeSet].Offset = offset
            activeSet = set
            for key, other in switches do
                other.SetSelected(key == set)
                sets[key].Frame.Visible = key == set
            end
            view.Content.Size = sets[set].Frame.Size
            view.SetPosition(0, sets[set].Offset)
            if sets[set].Rows[1] then sets[set].Rows[1]:Focus() end
        end)
    end
    local reset = button('ResetBindings', text('ResetControls'), main, layout(1, 0, 0, 24))
    reset.Root.GridRow = 5
    reset.Activated:Connect(function()
        local set = activeSet
        confirm(text('ConfirmResetBindings'), reset.Root, function()
            actions:ResetBindings(set)
            actions:SaveBindings()
        end)
    end)
    local function toggle(name, key, index)
        local fields = flow.Grid(side, {pixels(46), fraction(1)}, {fraction(1)})
        fields.GridRow = index
        fields.GridColumnGap = 6
        local item = button(name, '', fields, layout(0, 46, 0, 24))
        local caption = label(fields, text(key))
        caption.TextAlignV = alignment.Center
        local function update(value) item.Label.Text = interface(if value then 'On' else 'Off') end
        update(settings[name])
        settings:GetChangedSignal(name):Connect(update, item.Root)
        item.Activated:Connect(function() settings[name] = not settings[name] end)
    end
    toggle('InvertXAxis', 'InvertXAxis', 1)
    toggle('InvertYAxis', 'InvertYAxis', 3)
    toggle('EnableController', 'EnableController', 5)
    local sensitivityLabel = label(side, text('CameraSensitivity'), layout(1, 0, 0, 22))
    sensitivityLabel.TextAlignV = alignment.Center
    sensitivityLabel.GridRow = 7
    local sensitivity = theme.Slider.new()
    sensitivity.Root.Name = 'CameraSensitivity'
    sensitivity.Root.GridRow = 9
    sensitivity.Root.Parent = side
    sensitivity.Maximum, sensitivity.Minimum, sensitivity.Step = 5, .2, .01
    sensitivity.Value = settings.CameraSensitivity
    settings:GetChangedSignal('CameraSensitivity'):Connect(function(value) sensitivity.Value = value end, sensitivity.Root)
    sensitivity.ValueChanged:Connect(function(value) settings.CameraSensitivity = value end)

    return {Root = root, Focus = function() switches[activeSet].Root:Focus() end, CloseCapture = closeCapture}
end

return table.freeze({new = new})
