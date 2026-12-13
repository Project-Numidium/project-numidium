local UI = OpenMW.UI
local Enum = OpenMW.Enum
local LayoutVector = UI.LayoutVector
local Fill = LayoutVector.new(1, 0, 1, 0)

local function CreateFlex(Parent, Direction, Gap, Padding)
    local Container = UI.Flex.new()
    Container.Size = Fill
    Container.FlexDirection = Direction
    Container.FlexAlignItems = Enum.Alignment.Stretch
    Container.FlexGap = Gap or 0
    if Padding then Container.Padding = Padding end
    Container.Parent = Parent
    return Container
end

local function CreateGrid(Parent, Columns, Rows, Padding)
    local Container = UI.Grid.new()
    Container.Size = Fill
    Container.GridTemplateColumns = Columns
    Container.GridTemplateRows = Rows
    if Padding then Container.Padding = Padding end
    Container.Parent = Parent
    return Container
end

local function CreateCell(Parent, Padding)
    local Track = {UI.GridTrack.Fraction(1)}
    return CreateGrid(Parent, Track, Track, Padding)
end

return table.freeze({
    Cell = CreateCell,
    Row = function(Parent, Gap, Padding) return CreateFlex(Parent, Enum.FlexDirection.Row, Gap, Padding) end,
    Column = function(Parent, Gap, Padding) return CreateFlex(Parent, Enum.FlexDirection.Column, Gap, Padding) end,
    Grid = CreateGrid,
})
