local Services = Numidium.Services
local UI = Numidium.UI
local Layout = require('scripts.numidium-v2.ui.layout')
local Text = require('scripts.numidium-v2.morrowind.ui.conversation.text')
local Controls = require('scripts.numidium-v2.morrowind.ui.inventory.controls')
local UIService = Services.UIService
local InputActionService = Services.InputActionService
local LayoutVector = UI.LayoutVector
local fill = LayoutVector.new(1, 0, 1, 0)
local key = 'Morrowind.Console'
local failure = Numidium.Colors:FromHex('#ff826d')
local Console = {}
Console.__index = Console

function Console.new()
    local self = setmetatable({}, Console)
    self.History = {}
    local limit = UIService.HistoryLimit

    if limit > 0 then
        local saved = UIService:GetHistory(key)
        for index = math.max(1, #saved - limit + 1), #saved do
            table.insert(self.History, saved[index])
        end
    end

    self.Index = #self.History + 1
    self.Sequence = 0
    self.Lines = {}
    self.Startup = UIService.StartupCommands
    self.Next = 1
    self.Channel = Services.ReplicationService:GetEvent('Numidium.Command')
    self.Selection = Services.ReplicationService:GetEvent('Numidium.Command.Select')

    return self
end

function Console:Append(text, color)
    if text == '' then
        return
    end

    for line in text:gmatch('[^\r\n]+') do
        if #self.Lines >= 192 then
            table.remove(self.Lines, 1):Destroy()
        end

        table.insert(self.Lines, Text.Paragraph(self.Rows, line, color))
    end

    self.ScrollFrames = 3
end

function Console:Select(object)
    self.PendingId = nil
    self.Selected = object
    local name = object and (if object.Name ~= '' then object.Name else object.ClassName)
    self.Window.Heading.Text = if object then 'Console  -  ' .. name .. '  [' .. object.Id .. ']' else 'Console'
end

function Console:SelectionFailed(id)
    if id == self.PendingId then
        self:Select(nil)
        self:Append('Reference [' .. id .. '] is not available in the active world.', failure)
    end
end

function Console:Pick(event)
    if event.ButtonName ~= 'Left' then
        return
    end

    local x, y = UIService:GetPointerPosition()

    if not Controls.Contains(self.Window.Root, x, y) then
        local width, height = UI.GetViewportSize()
        local RenderService = Services.RenderService
        local origin = RenderService:WorldPointFromViewport(x / width, y / height)
        local point = RenderService:WorldPointFromViewport(x / width, y / height, 8192)
        local hit = origin and point and Services.PhysicsService:Raycast(origin, point, {IgnoreActors = false, Visual = true})

        local object = hit and hit.Object
        self:Select(if object == self.Selected then nil else object)

        if hit and not object and hit.ObjectId then
            self.PendingId = hit.ObjectId
            self.PendingSeconds = 0
            self.Window.Heading.Text = 'Console  -  Selecting [' .. hit.ObjectId .. ']'
            self.Selection:FireServer(hit.ObjectId)
        end
    end

    self.Input:Focus()
end

function Console:CreateWindow()
    local root = UI.Frame.new()
    root.Name = 'ConsoleOverlay'
    root.Size = fill
    root.Overlay = true
    root.ZIndex = 120
    root.Parent = UI.Root
    self.Root = root

    local window = UI.Morrowind.TitledWindow.new('Console', {MinimumWidth = 320, MinimumHeight = 140})
    self.Window = window
    window.Root.Name = 'CommandConsole'
    window.Root.Parent = root
    window.UseSavedBounds(key)

    local content = window.Root:FindFirstDescendantByName('InnerContent')
    local body = Layout.Column(content, 6, UI.Insets.new(7, 6, 7, 7))
    local scroll = UI.Morrowind.ScrollPanel.new()
    scroll.Root.Size = LayoutVector.new(1, 0, 0, 0)
    scroll.Root.FlexGrow = 1
    scroll.Root.Parent = body
    scroll.Content.FitHeightToContent = true
    self.Scroll = scroll
    self.Rows = Layout.Column(scroll.Content, 2)
    self.Rows.Size = LayoutVector.new(1, 0, 0, 0)
    self.Rows.FitHeightToContent = true

    local input = UI.TextBox.new()
    input.Name = 'CommandLine'
    input.Size = LayoutVector.new(1, 0, 0, 26)
    input.Parent = body
    self.Input = input
    input.Submitted:Connect(function(line) self:Submit(line) end)
    self:Append('Type help or help <command>. Tab completes names. Up/Down recalls commands.', Text.Heading)
    self:Append('Click a world object to select it. Use ObjectInfo for its assets or player-> to target yourself.', Text.Normal)
end

function Console:Open()
    if not self.Root then
        self:CreateWindow()
    end

    self.Root.Visible = true
    self.Window.FitViewport()
    self.Capture = UIService:CaptureInput(self.Root, {InitialFocus = self.Input, CursorMode = Numidium.Enum.CursorMode.Free, Pause = true})
end

function Console:Close()
    self.Capture:Release()
    self.Capture = nil
    self.Window.CancelDrag()
    self.Root.Visible = false
    self.Completion = nil
    self.Input.Text = ''
    self.Index = #self.History + 1
    self:Select(nil)
end

function Console:Send(line, complete, startup)
    if self.PendingId and not startup then
        self:Append('Waiting for the selected reference.', failure)
        return
    end

    if #line > 512 or line:find('%c') or not utf8.len(line) then
        self:Append('Enter a single line of up to 512 bytes.', failure)
        return
    end

    if self.Selected and not self.Selected.IsValid and not startup then
        self:Select(nil)
        self:Append('Target no longer exists. Select another object.', failure)
        return
    end

    self.Sequence += 1

    if complete then
        self.Completion = {Sequence = self.Sequence, Line = line}
    else
        self:Append('> ' .. line, Text.Heading)
    end

    if startup then
        self.Waiting = self.Sequence
        self.WaitSeconds = 0
    end

    if self.Selected and not startup then
        self.Channel:FireServer(self.Sequence, line, complete, self.Selected)
    else
        self.Channel:FireServer(self.Sequence, line, complete)
    end
end

function Console:Submit(line)
    line = line:match('^%s*(.-)%s*$')
    if line == '' then
        return
    end

    self.Completion = nil
    self:Send(line, false)
    local history = self.History

    if #line <= 512 and not line:find('%c') and history[#history] ~= line then
        table.insert(history, line)
        local limit = UIService.HistoryLimit
        if #history > (if limit > 0 then limit else 256) then
            table.remove(history, 1)
        end

        if limit > 0 and not UIService:SaveHistory(key, history) then
            self:Append('Could not save command history.', failure)
        end
    end

    self.Index = #history + 1
    self.Input.Text = ''
    self.Input:Focus()
end

local function Asset(path, source)
    return (if path == '' then '[None]' else path) .. (if source == '' then '' else '  [' .. source .. ']')
end

function Console:ShowAssets(object)
    local ok, info = pcall(function() return object:GetRenderInfo() end)
    if not ok or not info then
        self:Append('Render information unavailable for this reference.', failure)
        return
    end

    local file = if info.ContentFile then string.format('%d [%s]', info.ContentIndex, info.ContentFile) else '[Runtime]'
    self:Append('Content file: ' .. file, Text.Normal)
    self:Append('Reference: ' .. info.ReferenceIndex .. '  Record: ' .. info.RecordId, Text.Normal)
    local grid = if info.GridX then string.format('  Grid: %d, %d', info.GridX, info.GridY) else ''
    self:Append('Cell: ' .. info.Cell .. grid .. '  Scale: ' .. info.Scale, Text.Normal)

    if info.Script then
        self:Append('Script: ' .. info.Script, Text.Normal)
    end

    for _, model in info.Models do
        local part = if model.Part == '' then 'Model' else model.Part
        local suffix = if model.FromTemplate then ' (template)' else ''
        self:Append(part .. ': ' .. Asset(model.Path, model.Source) .. suffix, Text.Heading)
        local shown = {}

        for _, texture in model.Textures do
            local kind = if texture.Type == '' then 'Texture' else texture.Type
            local line = '    ' .. kind .. ': ' .. Asset(texture.Path, texture.Source)

            if not shown[line] then
                shown[line] = true
                self:Append(line, Text.Normal)
            end
        end
    end
end

function Console:Receive(sequence, ok, replacement, ...)
    local text = table.concat({...})

    if sequence == self.Waiting then
        self.Waiting = nil
        print('Console', text)
    end

    if self.Completion and sequence == self.Completion.Sequence then
        local line = self.Completion.Line
        self.Completion = nil

        if self.Input.Text ~= line then
            return
        end

        if replacement ~= '' then
            self.Input.Text = replacement
        end
    end

    self:Append(text, if ok then Text.Normal else failure)

    if ok and type(replacement) == 'userdata' then
        self:ShowAssets(replacement)
    end
end

function Console:OnKey(event)
    if not self.Capture then
        return
    end

    local name = event.ScanCodeName
    local binding = InputActionService:GetBinding('Console', 'KeyboardMouse')

    if name == 'Escape' or (binding and binding.Kind == 'Key' and event.ScanCode == binding.Code) then
        self.Closing = true
    elseif name == 'Tab' then
        self:Send(self.Input.Text, true)
    elseif name == 'Up' or name == 'Down' then
        if self.Index > #self.History then
            self.Draft = self.Input.Text
        end

        self.Index = math.clamp(self.Index + (if name == 'Up' then -1 else 1), 1, #self.History + 1)
        self.Input.Text = self.History[self.Index] or self.Draft
    elseif name == 'PageUp' or name == 'PageDown' then
        local _, y = self.Scroll.GetPosition()
        self.Scroll.SetPosition(0, math.max(0, y + self.Scroll.Root.AbsoluteSize.Y * (if name == 'PageUp' then -1 else 1)))
    end
end

function Console:Update(delta)
    if self.Closing then
        self.Closing = nil
        self:Close()
    end

    if self.Waiting then
        self.WaitSeconds += delta
        if self.WaitSeconds > 30 then
            print('No response to startup command. Stopping command file.')
            self.Startup = nil
            self.Waiting = nil
        end
    end

    if not self.Startup and not self.Capture then
        return
    end

    if self.PendingId then
        local object = Services.WorldService:GetObjectById(self.PendingId)
        self.PendingSeconds += delta

        if object then
            self:Select(object)
        elseif self.PendingSeconds > 3 then
            self:SelectionFailed(self.PendingId)
        end
    end

    local player = Services.PlayerService.LocalPlayer

    if self.Startup and not self.Waiting and player and player.Actor then
        local line = self.Startup[self.Next]
        if line then
            self.Next += 1

            if not line:match('^%s*[;#]') and line:find('%S') then
                if not self.Root then
                    self:CreateWindow()
                    self.Root.Visible = false
                end

                self:Send(line, false, true)
            end
        else
            self.Startup = nil
        end
    end

    if self.Capture and self.ScrollFrames > 0 then
        self.Scroll.SetPosition(0, self.Rows.AbsoluteSize.Y)
        self.ScrollFrames -= 1
    end
end

function Console:Mount()
    self.Selection.OnClientEvent:Connect(function(id) self:SelectionFailed(id) end)
    self.Channel.OnClientEvent:Connect(function(...) self:Receive(...) end)
    Services.UserInputService.PointerDown:Connect(function(event)
        if self.Capture then
            self:Pick(event)
        end
    end)
    Services.UserInputService.KeyDown:Connect(function(event) self:OnKey(event) end)
    Services.RunService.PreRender:Connect(function(delta) self:Update(delta) end)
    Services.PlayerControlService.InputStep:Connect(function(state)
        if state.Private and state.UiEnabled and state.Window == 'None' and not UIService:IsInputCaptured()
            and not Numidium.MorrowindServices.InteractionService:GetCurrent() and InputActionService:WasPressed('Console') then
            self:Open()
        end
    end)
end

return table.freeze(Console)
