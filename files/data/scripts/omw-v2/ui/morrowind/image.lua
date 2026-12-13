local UI = OpenMW.UI

local function CreateImageLabel(parent, source, size, tileHorizontal, tileVertical)
    local image = UI.ImageLabel.new()
    image.Source = source
    image.Size = size

    if tileHorizontal then
        image.TileHorizontal = true
    end

    if tileVertical then
        image.TileVertical = true
    end

    image.Parent = parent

    return image
end

return table.freeze({new = CreateImageLabel})
