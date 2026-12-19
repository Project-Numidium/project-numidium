local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local interfaceSettings = Numidium.Services.SettingsService.Interface
local Box = require('scripts.numidium-v2.morrowind.ui.components.box')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')

local fill = LayoutVector.new(1, 0, 1, 0)

local MessageBox = {}

function MessageBox.new(thick, opaque)
    local border = if thick then 4 else 2
    local root = Box.new(nil, nil, nil, thick)

    root.Name = 'MessageBox'

    local interior = UI.Frame.new()
    interior.Size = fill
    interior.Padding = UI.Insets.new(border, border, border, border)
    interior.Parent = root

    local background = Image.new(interior, 'black', fill)
    background.Name = 'Background'
    background.ContributesToContentSize = false
    if not opaque then
        background.Opacity = interfaceSettings.MenuOpacity

        interfaceSettings:GetChangedSignal('MenuOpacity'):Connect(function()
            background.Opacity = interfaceSettings.MenuOpacity
        end, background)
    end

    local content = UI.Frame.new()
    content.Name = 'InnerContent'
    content.Size = fill
    content.Parent = interior

    return table.freeze({Root = root, Content = content, Background = background})
end

return table.freeze(MessageBox)
