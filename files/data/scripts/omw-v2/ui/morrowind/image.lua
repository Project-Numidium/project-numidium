local UI = OpenMW.UI

local function CreateImageLabel(Parent, Source, Size, TileHorizontal, TileVertical)
    local Image = UI.ImageLabel.new()
    Image.Source = Source
    Image.Size = Size
    if TileHorizontal then Image.TileHorizontal = true end
    if TileVertical then Image.TileVertical = true end
    Image.Parent = Parent
    return Image
end

return table.freeze({new = CreateImageLabel})
