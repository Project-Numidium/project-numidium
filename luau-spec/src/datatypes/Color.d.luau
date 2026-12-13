declare extern type ColorRgb with
    read x: number
    read y: number
    read z: number
end

declare extern type ColorRgba extends ColorRgb with
    read w: number
end

declare extern type Color with
    read r: number
    read g: number
    read b: number
    read a: number
    function asHex(self): string
    function asRgb(self): ColorRgb
    function asRgba(self): ColorRgba
end
