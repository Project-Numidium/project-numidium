local UI = OpenMW.UI
local LayoutVector = UI.LayoutVector
local Fill = LayoutVector.new(1, 0, 1, 0)
local Enum = OpenMW.Enum
local Layout = require('scripts.omw-v2.ui.layout')
local Image = require('scripts.omw-v2.ui.morrowind.image')
local Panel = require('scripts.omw-v2.ui.morrowind.panel')

local MessageModal = {}
MessageModal.__index = MessageModal

function MessageModal.new(Parent, Options)
    local self = setmetatable({}, MessageModal)
    self.Parent = Parent
    Options = Options or {}
    self.Width, self.Height = Options.Width or 320, Options.Height or 96
    self.Background = Options.Background
    self.Root = UI.Frame.new()
    self.Root.Name = 'MessageModal'
    self.Root.Overlay = true
    self.Root.Size = Fill
    self.Root.ZIndex = Options.ZIndex or 3
    self.Root.Visible = false
    self.Root.Parent = self.Parent
    self.Root.PointerDown:Connect(function() end)

    local Shade = Image.new(self.Root, 'black', Fill)
    Shade.Opacity = .55
    local Layer = Layout.Cell(self.Root)
    Layer.ZIndex = 1
    self.Panel = Panel.new()
    self.Panel.Parent = Layer
    self.Panel.GridAlignSelf, self.Panel.GridJustifySelf = Enum.Alignment.Center, Enum.Alignment.Center
    self.Panel.ZIndex = 1
    local Interior = UI.Frame.new()
    Interior.Size = Fill
    Interior.Padding = UI.Insets.new(4, 4, 4, 4)
    Interior.Parent = self.Panel
    Image.new(Interior, 'black', Fill).Opacity = .95
    local Content = UI.Frame.new()
    Content.Name = 'InnerContent'
    Content.Size = Fill
    Content.Parent = Interior

    OpenMW.Services.RunService.PreRender:Connect(function()
        if self.Root.Visible then self:FitToParent() end
    end, self.Root)

    return table.freeze({
        Root = self.Root,
        Content = Content,
        Open = function(InitialFocus, RestoreFocus) self:Open(InitialFocus, RestoreFocus) end,
        Close = function() return self:Close() end,
    })
end

function MessageModal:FitToParent()
    local Size = self.Parent.AbsoluteSize
    local FittedWidth, FittedHeight = math.min(self.Width, Size.X), math.min(self.Height, Size.Y)
    if FittedWidth == self.LastWidth and FittedHeight == self.LastHeight then return end
    self.LastWidth, self.LastHeight = FittedWidth, FittedHeight
    self.Panel.Size = LayoutVector.new(0, FittedWidth, 0, FittedHeight)
end

function MessageModal:Open(InitialFocus, RestoreFocus)
    if self.Root.Visible then return end
    self.ReturnFocus = RestoreFocus
    if self.Background then
        self.BackgroundEnabled = self.Background.Enabled
        self.Background.Enabled = false
    end
    self:FitToParent()
    self.Root.Visible = true
    if InitialFocus then InitialFocus:Focus() end
end

function MessageModal:Close()
    if not self.Root.Visible then return false end
    self.Root.Visible = false
    if self.Background then self.Background.Enabled = self.BackgroundEnabled end
    if self.ReturnFocus then self.ReturnFocus:Focus() end
    self.ReturnFocus = nil
    return true
end

return table.freeze({new = MessageModal.new})
