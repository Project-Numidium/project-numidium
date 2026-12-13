local ui = OpenMW.UI
local enum = OpenMW.Enum
local size = ui.LayoutVector.new
local fill = size(1, 0, 1, 0)

local function flex(parent, direction, gap, padding)
    local container = ui.Flex.new()
    container.Size = fill
    container.FlexDirection = direction
    container.FlexAlignItems = enum.Alignment.Stretch
    container.FlexGap = gap or 0
    if padding then container.Padding = padding end
    container.Parent = parent
    return container
end

local function grid(parent, columns, rows, padding)
    local container = ui.Grid.new()
    container.Size = fill
    container.GridTemplateColumns = columns
    container.GridTemplateRows = rows
    if padding then container.Padding = padding end
    container.Parent = parent
    return container
end

return table.freeze({
    Row = function(parent, gap, padding) return flex(parent, enum.FlexDirection.Row, gap, padding) end,
    Column = function(parent, gap, padding) return flex(parent, enum.FlexDirection.Column, gap, padding) end,
    Grid = grid,
})
