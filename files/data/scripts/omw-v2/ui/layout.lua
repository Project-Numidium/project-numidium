local UI = OpenMW.UI
local Enum = OpenMW.Enum
local LayoutVector = UI.LayoutVector
local fill = LayoutVector.new(1, 0, 1, 0)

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

local function CreateGrid(parent, columns, rows, padding)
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

local function CreateCell(parent, padding)
    local track = {UI.GridTrack.Fraction(1)}
    return CreateGrid(parent, track, track, padding)
end

return table.freeze({
    Cell = CreateCell,
    Row = function(parent, gap, padding) return CreateFlex(parent, Enum.FlexDirection.Row, gap, padding) end,
    Column = function(parent, gap, padding) return CreateFlex(parent, Enum.FlexDirection.Column, gap, padding) end,
    Grid = CreateGrid,
})
