local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Alignment = Numidium.Enum.Alignment
local Colors = Numidium.Colors
local Services = Numidium.Services
local RunService = Services.RunService
local UserInputService = Services.UserInputService

local palette = table.freeze({
    Panel = Colors:FromHex('#0e1823'),
    Track = Colors:FromHex('#253648'),
    Text = Colors:FromHex('#eff6fd'),
    Muted = Colors:FromHex('#afc1d4'),
    Frames = Colors:FromHex('#67e5be'),
    Resources = Colors:FromHex('#83c8ff'),
    Slow = Colors:FromHex('#ffcb76'),
    Spike = Colors:FromHex('#ff816d'),
})
local width = 300
local barCount = 60
local scale = 1

local function GetScale()
    local viewWidth, viewHeight = UI.GetViewportSize()

    return math.min(1, viewWidth / (2 * width + 24), viewHeight / 478)
end

local function Pixels(value)
    return math.round(value * scale)
end

local function Rectangle(parent, x, y, w, h, color)
    local image = UI.ImageLabel.new()
    image.Source = 'white'
    image.ColorTint = color
    image.Position = LayoutVector.new(0, Pixels(x), 0, Pixels(y))
    image.Size = LayoutVector.new(0, math.max(1, Pixels(w)), 0, math.max(1, Pixels(h)))
    image.Parent = parent

    return image
end

local function Label(parent, y, text, color, right, size)
    local label = UI.TextLabel.new()
    label.Font = 'MonoFont'
    label.TextSize = math.max(1, Pixels(size or 14))
    label.TextColor = color
    label.TextAlignH = if right then Alignment.End else Alignment.Start
    label.TextAlignV = Alignment.Center
    label.Text = text
    label.Position = LayoutVector.new(0, Pixels(12), 0, Pixels(y))
    label.Size = LayoutVector.new(1, -Pixels(24), 0, Pixels(20))
    label.Parent = parent

    return label
end

local function Panel(name, right, height, accent)
    local root = UI.Frame.new()
    root.Name = name
    root.Enabled = false
    root.Overlay = true
    root.ZIndex = 1000
    root.Size = LayoutVector.new(0, Pixels(width), 0, Pixels(height))
    root.Position = if right then LayoutVector.new(1, -Pixels(width + 8), 0, Pixels(8)) else LayoutVector.new(0, Pixels(8), 0, Pixels(8))

    local background = Rectangle(root, 0, 0, width, height, palette.Panel)
    background.Opacity = 0.93
    Rectangle(root, 0, 0, 3, height, accent)
    root.Parent = UI.Root

    return root
end

local function Row(root, y, name)
    Label(root, y, name, palette.Muted)
    return Label(root, y, '-', palette.Text, true)
end

local function Milliseconds(value)
    return if value then string.format('%.2f', value) else '-'
end

local function Count(value)
    return if value then tostring(value) else '-'
end

local function Pair(first, second)
    return Count(first) .. ' / ' .. Count(second)
end

local Diagnostics = {}
Diagnostics.__index = Diagnostics

function Diagnostics.new()
    local self = setmetatable({
        Mode = 0,
        Resources = false,
        Service = Services.PerformanceService,
    }, Diagnostics)

    UserInputService.ReservedKeyDown:Connect(function(event) self:OnKeyDown(event) end)
    RunService.Stopping:Connect(function() self:Stop() end)

    return self
end

function Diagnostics:CreateFrames()
    local height = if self.Mode == 1 then 34 elseif self.Mode == 2 then 252 else 462
    local root = Panel('FrameDiagnostics', false, height, palette.Frames)

    self.Frames = root
    self.Fps = Label(root, 7, 'FPS', palette.Frames, false, 17)
    self.Interval = Label(root, 7, '-', palette.Text, true, 16)

    if self.Mode == 1 then
        return
    end

    self.Low = Label(root, 32, '', palette.Muted)
    self.Peak = Label(root, 32, '', palette.Muted, true)
    Rectangle(root, 12, 79, 276, 1, palette.Track)
    self.Bars = {}

    for index = 1, barCount do
        local bar = Rectangle(root, 12 + (index - 1) * 4, 95, 3, 1, palette.Frames)
        bar.Visible = false
        self.Bars[index] = bar
    end

    Label(root, 51, '40', palette.Muted, true, 12)
    Label(root, 70, '16.7', palette.Muted, true, 12)
    Label(root, 101, 'CPU  /  MS', palette.Frames)
    self.Simulation = Row(root, 122, 'Local simulation')
    self.Scripts = Row(root, 142, 'Luau pre-render')
    self.Scene = Row(root, 162, 'Scene update')
    self.Record = Row(root, 182, 'Record + submit')
    self.Gpu = Row(root, 202, 'GPU total')
    self.Device = Label(root, 225, '', palette.Muted, false, 12)

    if self.Mode == 2 then
        return
    end

    self.Physics = Row(root, 248, 'Motion / rigid')
    self.Wait = Row(root, 268, 'Wait / present')
    Label(root, 290, 'GPU PASSES  /  MS', palette.Frames)
    self.Prepare = Row(root, 311, 'Prepare / shadow')
    self.Reflection = Row(root, 331, 'Mirror / main')
    Label(root, 354, 'INDIRECT DRAWS  /  MAIN', palette.Frames)
    self.Draws = Row(root, 375, 'Draws / tris')
    self.Visible = Row(root, 395, 'Visible / culled')
    self.Groups = Row(root, 415, 'Groups / runs')
    self.Cache = Row(root, 435, 'Shadows cached')
end

function Diagnostics:CreateResources()
    local root = Panel('ResourceDiagnostics', true, 346, palette.Resources)

    self.ResourcePanel = root
    Label(root, 7, 'RESOURCES', palette.Resources, false, 16)
    self.Resolution = Label(root, 7, '', palette.Text, true)
    self.Memory = Row(root, 32, 'Resident memory')
    Label(root, 57, 'CACHE', palette.Resources)
    Label(root, 57, 'COUNT / HIT %', palette.Muted, true)
    self.Caches = {}

    for index, entry in ipairs({
        {Name = 'Image', Title = 'Textures'},
        {Name = 'Nif', Title = 'NIF models'},
        {Name = 'Node', Title = 'Scene models'},
        {Name = 'Keyframe', Title = 'Animations'},
        {Name = 'Collision geometry', Title = 'Collision'},
    }) do
        self.Caches[entry.Name] = Row(root, 58 + index * 20, entry.Title)
    end

    Label(root, 184, 'STREAMING', palette.Resources)
    self.Queue = Row(root, 206, 'Queued / workers')
    self.Releases = Row(root, 226, 'Pending releases')
    self.Terrain = Row(root, 246, 'Terrain chunks')
    self.Textures = Row(root, 266, 'Terrain textures')
    self.Pages = Row(root, 286, 'Object pages')
    self.Placements = Row(root, 306, 'Page placements')
end

function Diagnostics:Layout()
    scale = GetScale()

    if self.Frames then
        self.Frames:Destroy()
        self.Frames = nil
        self.Bars = nil
    end

    if self.ResourcePanel then
        self.ResourcePanel:Destroy()
        self.ResourcePanel = nil
        self.Caches = nil
    end

    if self.Mode > 0 then
        self:CreateFrames()
    end

    if self.Resources then
        self:CreateResources()
    end
end

function Diagnostics:OnKeyDown(event)
    if event.ScanCodeName == 'F3' then
        self.Mode = (self.Mode + 1) % 4
    elseif event.ScanCodeName == 'F4' then
        self.Resources = not self.Resources
    else
        return
    end

    self:Layout()
    self.Service:SetMonitoring(self.Mode > 0, self.Mode >= 2, self.Resources)
    self.Elapsed = 1

    if self.Mode == 0 and not self.Resources then
        self:Stop()
    elseif not self.UpdateConnection then
        self.UpdateConnection = RunService.PreRender:Connect(function(dt) self:Update(dt) end)
    end
end

function Diagnostics:Stop()
    if self.UpdateConnection then
        self.UpdateConnection:Disconnect()
        self.UpdateConnection = nil
    end

    self.Service:SetMonitoring(false, false, false)
end

function Diagnostics:ShowGraph(times)
    local sorted = table.clone(times)
    table.sort(sorted)
    local slowCount = math.ceil(#sorted / 100)
    local slow = 0

    for index = #sorted - slowCount + 1, #sorted do
        slow += sorted[index]
    end

    self.Low.Text = string.format('1%% low  %.0f', 1000 * slowCount / slow)
    self.Peak.Text = string.format('Peak  %.1f ms', sorted[#sorted])

    -- Keep the tallest spike in each pair of completed frames.
    for index, bar in ipairs(self.Bars) do
        local last = #times - (barCount - index) * 2
        bar.Visible = last > 0

        if last > 0 then
            local value = math.max(times[last], times[last - 1] or 0)
            local height = math.clamp(math.round(value), 1, 40)

            bar.Size = LayoutVector.new(0, math.max(1, Pixels(3)), 0, math.max(1, Pixels(height)))
            bar.Position = LayoutVector.new(0, Pixels(12 + (index - 1) * 4), 0, Pixels(96 - height))
            bar.ColorTint = if value > 33.33 then palette.Spike elseif value > 17 then palette.Slow else palette.Frames
        end
    end
end

function Diagnostics:ShowFrames(stats)
    local times = stats.FrameTimes
    local total = 0

    for _, interval in ipairs(times) do
        total += interval
    end

    if total > 0 then
        self.Fps.Text = string.format('%.1f FPS', 1000 * #times / total)
        self.Interval.Text = string.format('%.2f ms', total / #times)

        if self.Mode >= 2 then
            self:ShowGraph(times)
        end
    end

    if self.Mode >= 2 then
        self.Device.Text = stats.Device
        self.Simulation.Text = Milliseconds(stats.LocalSimulation)
        self.Scripts.Text = Milliseconds(stats.ClientPreRender)
        self.Scene.Text = Milliseconds(stats.Scene)
        self.Record.Text = Milliseconds(stats.RecordSubmit)
        self.Gpu.Text = Milliseconds(stats.GPU)
    end

    if self.Mode == 3 then
        self.Physics.Text = Pair(Milliseconds(stats.PlayerMovement), Milliseconds(stats.RigidBodyPhysics))
        self.Wait.Text = Pair(Milliseconds(stats.Wait), Milliseconds(stats.Present))
        self.Prepare.Text = Pair(Milliseconds(stats.GPUPrepare), Milliseconds(stats.GPUShadows))
        self.Reflection.Text = Pair(Milliseconds(stats.GPUReflection), Milliseconds(stats.GPUMain))
        self.Draws.Text = Pair(stats.Draws, stats.Triangles)
        self.Visible.Text = Pair(stats.Visible, stats.Culled)
        self.Groups.Text = Pair(stats.DrawGroups, stats.Runs)
        self.Cache.Text = Pair(stats.CachedCascades, stats.Cascades)
    end
end

function Diagnostics:ShowResources(stats)
    local resources = stats.Resources
    self.Resolution.Text = string.format('%d x %d', stats.Width, stats.Height)
    self.Memory.Text = if stats.ResidentBytes then string.format('%.0f MiB', stats.ResidentBytes / 1048576) else '-'

    for name, label in pairs(self.Caches) do
        local requests = resources[name .. ' Get'] or 0
        local hits = resources[name .. ' Hit'] or 0
        local rate = if requests > 0 then string.format('%.1f%%', hits * 100 / requests) else '-'

        label.Text = Pair(resources[name .. ' Count'], rate)
    end

    self.Queue.Text = Pair(resources.Queued, resources.Workers)
    self.Releases.Text = Count(resources.Releases)
    self.Terrain.Text = Count(stats.TerrainChunks)
    self.Textures.Text = Count(stats.TerrainTextures)
    self.Pages.Text = Count(stats.Pages)
    self.Placements.Text = Count(stats.Placements)
end

function Diagnostics:Update(dt)
    self.Elapsed += dt

    if self.Elapsed < 0.2 then
        return
    end

    self.Elapsed = 0

    if scale ~= GetScale() then
        self:Layout()
    end

    local stats = self.Service:GetSnapshot()

    if self.Mode > 0 then
        self:ShowFrames(stats)
    end

    if self.Resources then
        self:ShowResources(stats)
    end
end

return table.freeze(Diagnostics)
