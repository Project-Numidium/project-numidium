local UI = OpenMW.UI
local LayoutVector = UI.LayoutVector
local fill = LayoutVector.new(1, 0, 1, 0)
local Enum = OpenMW.Enum
local Layout = require('scripts.omw-v2.ui.layout')
local Image = require('scripts.omw-v2.morrowind.ui.components.image')
local Panel = require('scripts.omw-v2.morrowind.ui.components.panel')

local MessageModal = {}
MessageModal.__index = MessageModal

function MessageModal.new(parent, options)
    local self = setmetatable({}, MessageModal)
    self.Parent = parent
    options = options or {}
    self.Width, self.Height = options.Width or 320, options.Height or 96
    self.Background = options.Background

    self.Root = UI.Frame.new()
    self.Root.Name = 'MessageModal'
    self.Root.Overlay = true
    self.Root.Size = fill
    self.Root.ZIndex = options.ZIndex or 3
    self.Root.Visible = false
    self.Root.Parent = self.Parent

    self.Root.PointerDown:Connect(function() end)

    local shade = Image.new(self.Root, 'black', fill)
    shade.Opacity = .55

    local layer = Layout.Cell(self.Root)
    layer.ZIndex = 1

    self.Panel = Panel.new()
    self.Panel.Parent = layer
    self.Panel.GridAlignSelf, self.Panel.GridJustifySelf = Enum.Alignment.Center, Enum.Alignment.Center
    self.Panel.ZIndex = 1

    local interior = UI.Frame.new()
    interior.Size = fill
    interior.Padding = UI.Insets.new(4, 4, 4, 4)
    interior.Parent = self.Panel

    Image.new(interior, 'black', fill).Opacity = .95

    local content = UI.Frame.new()
    content.Name = 'InnerContent'
    content.Size = fill
    content.Parent = interior

    OpenMW.Services.RunService.PreRender:Connect(function()
        if self.Root.Visible then
            self:FitToParent()
        end
    end, self.Root)

    return table.freeze({
        Root = self.Root,
        Content = content,
        Open = function(initialFocus, restoreFocus) self:Open(initialFocus, restoreFocus) end,
        Close = function() return self:Close() end,
    })
end

function MessageModal:FitToParent()
    local size = self.Parent.AbsoluteSize
    local fittedWidth, fittedHeight = math.min(self.Width, size.X), math.min(self.Height, size.Y)

    if fittedWidth == self.LastWidth and fittedHeight == self.LastHeight then
        return
    end

    self.LastWidth, self.LastHeight = fittedWidth, fittedHeight
    self.Panel.Size = LayoutVector.new(0, fittedWidth, 0, fittedHeight)
end

function MessageModal:Open(initialFocus, restoreFocus)
    if self.Root.Visible then
        return
    end

    self.ReturnFocus = restoreFocus

    if self.Background then
        self.BackgroundEnabled = self.Background.Enabled
        self.Background.Enabled = false
    end

    self:FitToParent()
    self.Root.Visible = true

    if initialFocus then
        initialFocus:Focus()
    end
end

function MessageModal:Close()
    if not self.Root.Visible then
        return false
    end

    self.Root.Visible = false

    if self.Background then
        self.Background.Enabled = self.BackgroundEnabled
    end

    if self.ReturnFocus then
        self.ReturnFocus:Focus()
    end

    self.ReturnFocus = nil

    return true
end

return table.freeze({new = MessageModal.new})
