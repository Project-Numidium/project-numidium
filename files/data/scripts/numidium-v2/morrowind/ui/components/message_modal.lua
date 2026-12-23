local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local fill = LayoutVector.new(1, 0, 1, 0)
local Enum = Numidium.Enum
local Layout = require('scripts.numidium-v2.ui.layout')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local MessageBox = require('scripts.numidium-v2.morrowind.ui.components.message_box')

local MessageModal = {}
MessageModal.__index = MessageModal

function MessageModal.new(parent, options)
    local self = setmetatable({}, MessageModal)
    self.Parent = parent
    options = options or {}
    self.Background = options.Background
    self.Pause = options.Pause ~= false

    self.Root = UI.Frame.new()
    self.Root.Name = 'MessageModal'
    self.Root.Overlay = true
    self.Root.Size = fill
    self.Root.ZIndex = options.ZIndex or 3
    self.Root.Visible = false
    self.Root.Parent = self.Parent

    if options.DimBackground ~= false then
        local shade = Image.new(self.Root, 'black', fill)
        shade.Opacity = .55
    end

    local layer = Layout.Cell(self.Root)
    layer.ZIndex = 1

    local box = MessageBox.new(true, options.Opaque)
    self.Panel = box.Root
    self.Panel.Size = fill
    self.Panel.MaxWidth = options.Width or 320
    self.Panel.MaxHeight = options.Height or 96
    self.Panel.Parent = layer
    self.Panel.GridAlignSelf, self.Panel.GridJustifySelf = Enum.Alignment.Center, Enum.Alignment.Center
    self.Panel.ZIndex = 1

    return table.freeze({
        Root = self.Root,
        Panel = self.Panel,
        Content = box.Content,
        Open = function(initialFocus, restoreFocus) self:Open(initialFocus, restoreFocus) end,
        Close = function() return self:Close() end,
    })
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

    self.Root.Visible = true
    self.Root:BringToFront()

    self.InputCapture = Numidium.Services.UIService:CaptureInput(self.Root, {
        InitialFocus = initialFocus,
        Pause = self.Pause,
    })
end

function MessageModal:Close()
    if not self.Root.Visible then
        return false
    end

    self.InputCapture:Release()
    self.InputCapture = nil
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
