local UI = Numidium.UI
local Enum = Numidium.Enum
local LayoutVector = UI.LayoutVector
local fill = LayoutVector.new(1, 0, 1, 0)

local Layout = {}

local function CreateFlex(parent, direction, gap, padding)
    local container = UI.Flex.new()
    container.Size = fill
    container.FlexDirection = direction
    container.FlexAlignItems = Enum.Alignment.Stretch
    container.FlexGap = gap or 0

    if padding then
        container.Padding = padding
    end

    container.Parent = parent

    return container
end

function Layout.Grid(parent, columns, rows, padding)
    local container = UI.Grid.new()
    container.Size = fill
    container.GridTemplateColumns = columns
    container.GridTemplateRows = rows

    if padding then
        container.Padding = padding
    end

    container.Parent = parent

    return container
end

function Layout.Cell(parent, padding)
    local track = {UI.GridTrack.Fraction(1)}
    return Layout.Grid(parent, track, track, padding)
end

function Layout.Row(parent, gap, padding)
    return CreateFlex(parent, Enum.FlexDirection.Row, gap, padding)
end

function Layout.Column(parent, gap, padding)
    return CreateFlex(parent, Enum.FlexDirection.Column, gap, padding)
end

return table.freeze(Layout)
