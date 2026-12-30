local UI = Numidium.UI
local Services = Numidium.Services
local Run = Services.RunService
local Input = Services.UserInputService
local LayoutVector = UI.LayoutVector
local Alignment = Numidium.Enum.Alignment
local TextButton = require('scripts.numidium-v2.ui.components.text_button')
local Profiles = require('scripts.numidium-v2.ui.shader_profiles')

local Shaders = {}
Shaders.__index = Shaders

local width, height = 484, 650
local reflectionLevels = {[-1] = 'Auto', [0] = 'Sky', 'Land', 'World', 'FX', 'All'}
local slots = {'Default', 'Custom 1', 'Custom 2', 'Custom 3', 'Enhanced'}

function Shaders.new(game)
    local self = setmetatable({}, Shaders)
    self.Profiles = Profiles.new(game)
    self.Game = game
    self.Section = 'Lighting'
    self.Effect = 1
    self.Page = 1

    Run.WorldEntered:Connect(function()
        self.Profiles:Load()
        self.Ready = true
    end)
    Run.WorldLeft:Connect(function()
        self.Ready = false
        self:Close()
    end)
    Input.ReservedKeyDown:Connect(function(event) self:OnKeyDown(event) end)
    Input.KeyDown:Connect(function(event)
        if self.Root and event.ScanCodeName == 'Escape' then
            self:Close()
        end
    end)

    return self
end

function Shaders:OnKeyDown(event)
    if event.ScanCodeName ~= 'F2' or not self.Ready then
        return
    end

    if self.Root then
        self:Close()
    else
        self:Open()
    end
end

function Shaders:Pixels(value)
    return math.round(value * self.Scale)
end

function Shaders:Place(widget, parent, x, y, w, h)
    widget.Position = LayoutVector.new(0, self:Pixels(x), 0, self:Pixels(y))
    widget.Size = LayoutVector.new(0, self:Pixels(w), 0, self:Pixels(h))
    widget.Parent = parent
    return widget
end

function Shaders:Box(parent, x, y, w, h, color)
    local box = UI.ImageLabel.new()
    box.Source = 'white'
    box.ColorTint = color

    return self:Place(box, parent, x, y, w, h)
end

function Shaders:Label(parent, x, y, w, h, text, size, align)
    local label = UI.TextLabel.new()
    label.TextColor = self.Style.Text
    label.TextAlignH = align or Alignment.Start
    label.TextAlignV = Alignment.Center
    label.TextSize = self:Pixels((size or 18) * (self.Style.TextScale or 1))
    label.Text = text

    return self:Place(label, parent, x, y, w, h)
end

function Shaders:Button(parent, x, y, w, text, action, selected)
    local button = TextButton.new()
    button.Root.Name = text
    button.Label.Text = text
    button.Label.TextSize = self:Pixels(17 * (self.Style.TextScale or 1))
    button.Label.ZIndex = 2
    self:Place(button.Root, parent, x, y, w, 30)

    local face = self:Box(button.Root, 0, 0, w, 30, self.Style.Track)
    local line = self:Box(button.Root, 0, 28, w, 2, self.Style.Accent)
    line.ZIndex = 1

    local function Update()
        local highlight = button.Hovered or button.Focused or button.Selected
        face.ColorTint = if highlight then self.Style.Selected else self.Style.Track
        line.Visible = highlight
        button.Label.TextColor = if highlight then self.Style.Text else self.Style.Accent
    end

    button.StateChanged:Connect(Update)
    button.SetSelected(selected or false)
    button.Activated:Connect(function()
        self.Style.Play(text == 'Close' or text == 'Revert')
        action()
    end)

    return button
end

function Shaders:Field(parent, y, field, values)
    local accent = self.Style.Accent
    local track = self:Place(UI.Frame.new(), parent, 165, y, 169, 30)
    track.Name = field.Id
    track.Selectable = true
    self:Label(parent, 0, y, 162, 30, field.Label, 17)
    self:Box(track, 0, 12, 169, 6, self.Style.Track)

    local fill = self:Box(track, 0, 12, 0, 6, self.Style.Line)
    local handle = self:Box(track, 0, 6, 6, 18, accent)
    local number = self:Label(parent, 336, y, 56, 30, '', 17, Alignment.End)
    local range = field.Maximum - field.Minimum
    local logarithmic = field.Id == 'Exposure' and field.Minimum > 0
    local drag

    local function Update()
        local value = values[field.Id] or field.Default
        local t = if logarithmic then math.log(value / field.Minimum) / math.log(field.Maximum / field.Minimum) else (value - field.Minimum) / range
        fill.Size = LayoutVector.new(t, 0, 0, self:Pixels(6))
        handle.Position = LayoutVector.new(t, -self:Pixels(3), 0, self:Pixels(6))
        if field.Id == 'ReflectionDetail' and field.Section == 'Water' then
            number.Text = reflectionLevels[value]
        elseif field.Id == 'CloudQuality' or field.Id == 'VolumeQuality'
            or field.Id == 'TraceQuality' or field.Id == 'BounceQuality' then
            number.Text = ({'Off', 'Low', 'Med', 'High', 'Ultra'})[value + 1]
        elseif field.Integral or field.Id == 'CloudAltitude' then
            number.Text = tostring(value)
        else
            number.Text = string.format(if field.Step < 0.00999 then '%.3f' else '%.2f', value)
        end
    end

    local function Set(value)
        values[field.Id] = math.clamp(value, field.Minimum, field.Maximum)
        self.Profiles:Change()
        self:Status()
        Update()
    end

    local function Move(event)
        local t = math.clamp(event.LocalX / math.max(track.AbsoluteSize.X, 1), 0, 1)
        local value = if logarithmic then field.Minimum * (field.Maximum / field.Minimum) ^ t else field.Minimum + t * range
        Set(if t == 1 then field.Maximum else field.Minimum + math.round((value - field.Minimum) / field.Step) * field.Step)
    end

    track.PointerDown:Connect(function(event)
        if event.ButtonName == 'Left' then
            track:Focus()
            drag = event.DeviceId
            Move(event)
        end
    end)
    track.PointerMove:Connect(function(event)
        if drag and drag == event.DeviceId then
            Move(event)
        end
    end)
    track.PointerUp:Connect(function() drag = nil end)
    track.KeyDown:Connect(function(event)
        if event.ScanCodeName == 'Left' or event.ScanCodeName == 'Right' then
            Set(values[field.Id] + (if event.ScanCodeName == 'Left' then -field.Step else field.Step))
        end
    end)
    self:Button(parent, 400, y, 48, 'Reset', function() Set(field.Default) end)
    Update()
end

function Shaders:Status(message)
    local p = self.Profiles
    self.Compare.Label.Text = if p.Comparing then 'Show edits' else 'Compare'
    self.Compare.SetSelected(p.Comparing)

    for i, button in self.Slots do
        button.SetSelected(i - 1 == p.Index)
    end

    if message then
        self.Message.Text = message
    elseif p.Comparing then
        self.Message.Text = 'Showing original ' .. self.Style.Title .. ' lighting and effects.'
    elseif p.Missing then
        self.Message.Text = 'Unavailable effect skipped: ' .. p.Missing
    else
        local count = #p.Edit.Chain
        self.Message.Text = string.format('Previewing %s   /   %d custom %s', slots[p.Index + 1], count, if count == 1 then 'effect' else 'effects')
    end
end

function Shaders:ShowEffect()
    local p = self.Profiles
    local list = p.Effects
    local body = self.Body

    if #list == 0 then
        self:Label(body, 0, 10, 448, 30, 'No .nfx files found in shaders/effects/')
        return
    end

    self.Effect = math.clamp(self.Effect, 1, #list)
    local effect = list[self.Effect]
    local index, pass = p:Find(effect.Id)

    local function Next(step)
        self.Effect = (self.Effect + step - 1) % #list + 1
        self.Page = 1
        self:Draw()
    end

    self:Button(body, 0, 0, 32, '<', function() Next(-1) end)
    self:Label(body, 38, 0, 235, 30, string.format('%d/%d    %s', self.Effect, #list, effect.Name), 18)
    self:Button(body, 274, 0, 32, '>', function() Next(1) end)
    self:Button(body, 314, 0, 134, if index then 'Disable' else 'Enable', function()
        local message = p:Toggle(effect)
        self:Draw(message)
    end, index ~= nil)

    if effect.Stage then
        local info = string.format('%s   /   1:%d   /   %s', string.upper(effect.Stage), effect.Divisor, effect.Author)
        self:Label(body, 0, 37, 448, 22, info, 16).TextColor = self.Style.Accent
    end

    local description = self:Label(body, 0, 62, 448, if effect.Stage then 46 else 188, effect.Error or effect.Description or '', 16)
    description.TextWrapped = true
    description.TextAlignV = Alignment.Start

    if not pass then
        return
    end

    local pages = math.max(1, math.ceil(#effect.Parameters / 4))
    self.Page = math.min(self.Page, pages)

    for row = 1, 4 do
        local field = effect.Parameters[(self.Page - 1) * 4 + row]

        if field then
            self:Field(body, 111 + (row - 1) * 35, field, pass.Values)
        end
    end

    self.PassTime = self:Label(body, 283, 258, 165, 30, '', 16, Alignment.End)
    self.PassIndex = index
    self:Label(body, 0, 258, 112, 30, string.format('Pass %d of %d', index, #p.Edit.Chain), 17)
    self:Button(body, 112, 258, 78, 'Earlier', function()
        p:Move(effect.Id, -1)
        self:Draw()
    end)
    self:Button(body, 196, 258, 78, 'Later', function()
        p:Move(effect.Id, 1)
        self:Draw()
    end)

    if pages > 1 then
        self:Button(body, 282, 258, 62, string.format('%d / %d', self.Page, pages), function()
            self.Page = self.Page % pages + 1
            self:Draw()
        end)
    end
end

function Shaders:Draw(message)
    if self.Body then
        self.Body:Destroy()
    end

    self.PassTime = nil
    self.ReloadButton.Root.Visible = self.Section == 'Effects'
    self.Body = self:Place(UI.Frame.new(), self.Root, 18, 234, 448, 295)
    for name, button in self.Tabs do
        button.SetSelected(self.Section == name)
    end

    if self.Section == 'Effects' then
        self:ShowEffect()
    else
        local y = 0

        for _, field in self.Profiles.Fields do
            if (field.Section or 'Lighting') == self.Section then
                self:Field(self.Body, y, field, self.Profiles.Edit.Lighting)
                y += 48
            end
        end
    end

    self:Status(message)
end

function Shaders:Reload(force)
    if self.Profiles:Refresh(force) or force then
        self.Profiles:Normalize()
        self.Profiles:Preview(self.Profiles.Comparing)
        self:Draw('Refreshed effects from the VFS.')
    end
end

function Shaders:Mount()
    local w, h = UI.GetViewportSize()
    self.Width, self.Height = w, h
    self.Scale = math.min(1.2, (w - 16) / width, (h - 16) / height)
    self.Root = self:Place(UI.Frame.new(), UI.Root, 0, 0, width, height)
    self.Root.Name = 'ShaderSettings'
    self.Root.Position = LayoutVector.new(0, math.min(18, math.floor((w - self:Pixels(width)) / 2)), 0.5, -self:Pixels(height / 2))
    self.Root.Overlay = true
    self.Root:BringToFront()
    self:Box(self.Root, 0, 0, width, height, self.Style.Line)

    local paper = self:Box(self.Root, 2, 2, width - 4, height - 4, self.Style.Panel)

    if self.Style.Paper then
        paper.Source = self.Style.Paper
    end

    self:Label(self.Root, 18, 8, 255, 32, 'Graphics & shaders', 23)
    self.Stats = self:Label(self.Root, 274, 10, 192, 30, '', 16, Alignment.End)
    self:Label(self.Root, 18, 39, 335, 20, self.Style.Title .. '   /   Local presets', 15).TextColor = self.Style.Accent

    self.ReloadButton = self:Button(self.Root, 372, 32, 94, 'Reload', function() self:Reload(true) end)

    self.Slots = {}

    for column, i in {1, 5, 2, 3, 4} do
        self.Slots[i] = self:Button(self.Root, 18 + (column - 1) * 90, 66, 87, slots[i], function()
            self.Profiles:Select(i - 1)
            self:Draw()
        end)
    end

    self.Tabs = {}
    local x = 18

    local cycle = self.Game.EnhancedLighting and self.Game.EnhancedLighting.EnvironmentBlend
    local tabs = {
        {'Lighting', 72}, {'Shadows', 74}, {'Color', 50}, {'Glow', 48},
        {'Water', 55}, {'Detail', 58}, {'Effects', 67},
        {'Atmosphere', 108}, {'Clouds', 72}, {'Volumes', 88}, {'Scattering', 102}, {'Mist', 62},
        {'Materials', if cycle then 107 else 155},
        {'Foliage', if cycle then 95 else 139},
        {'Indirect', if cycle then 95 else 146},
    }

    if cycle then
        table.insert(tabs, {'Day & night', 139})
    end

    local y = 108

    for _, tab in tabs do
        if x + tab[2] > width - 18 then
            x = 18
            y += 40
        end

        local name = tab[1]
        self.Tabs[name] = self:Button(self.Root, x, y, tab[2], name, function()
            self.Section = name
            self:Draw()
        end)
        x += tab[2] + 4
    end

    self:Box(self.Root, 18, 531, 448, 1, self.Style.Line)
    self.Message = self:Label(self.Root, 18, 537, 448, 27, '', 16)
    self.Compare = self:Button(self.Root, 18, 569, 109, 'Compare', function()
        self.Profiles:Preview(not self.Profiles.Comparing)
        self:Status()
    end)
    self:Button(self.Root, 131, 569, 109, 'Revert', function()
        self.Profiles:Select(self.Profiles.Applied)
        self:Draw()
    end)
    self:Button(self.Root, 244, 569, 109, 'Apply', function()
        local ok = self.Profiles:Apply()
        self:Status(if ok then 'Saved ' .. slots[self.Profiles.Index + 1] .. ' for ' .. self.Style.Title else 'Could not save preset.')
    end)
    self:Button(self.Root, 357, 569, 109, 'Close', function() self:Close() end)
    self:Label(self.Root, 18, 606, 448, 29, 'Apply saves changes.  F2 or Esc discards edits.', 16)
    self:Draw()
    self.Capture = Services.UIService:CaptureInput(self.Root, {
        InitialFocus = self.Tabs[self.Section].Root,
        CursorMode = Numidium.Enum.CursorMode.Free,
        Pause = true,
    })
end

function Shaders:Open()
    if self.Root then
        return
    end

    self.Style = self.Game.ShaderTheme()
    self.Profiles:Refresh()
    self.Profiles:Select(self.Profiles.Applied)
    self:Mount()
    Services.ShaderService:SetProfiling(true)

    local elapsed, refresh, frames = 0, 0, 0

    self.Update = Run.PreRender:Connect(function(dt)
        local w, h = UI.GetViewportSize()

        if w ~= self.Width or h ~= self.Height then
            self:Unmount()
            self:Mount()
        end

        elapsed += dt
        refresh += dt
        frames += 1

        if elapsed >= 0.5 then
            local gpu, times = Services.ShaderService:GetTimings()

            if self.PassTime then
                local sample = times[self.PassIndex]
                self.PassTime.Text = if sample and not self.Profiles.Comparing then string.format('%.3f ms', sample) else ''
            end

            local suffix = if gpu then string.format('   GPU %.2f ms', gpu) else ''
            self.Stats.Text = string.format('%.0f FPS%s', frames / elapsed, suffix)
            elapsed, frames = 0, 0
        end

        if refresh >= 1 then
            refresh = 0
            self:Reload(false)
        end
    end)
end

function Shaders:Unmount()
    self.Capture:Release()
    self.Root:Destroy()
    self.Root, self.Body, self.Capture = nil, nil, nil
end

function Shaders:Close()
    if self.Root then
        Services.ShaderService:SetProfiling(false)
        self.Update:Disconnect()
        self:Unmount()

        if self.Ready then
            self.Profiles:Select(self.Profiles.Applied)
        end
    end
end

return table.freeze(Shaders)
