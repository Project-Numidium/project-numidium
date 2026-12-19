local util = require('numidium.util')

local function shallowLayoutCopy(source, target)
    for k in pairs(target) do
        target[k] = nil
    end
    for k, v in pairs(source) do
        target[k] = v
    end
    return target
end

---
-- @type Templates
-- @usage
-- local I = require('numidium.interfaces')
-- local ui = require('numidium.ui')
-- local auxUi = require('numidium_aux.ui')
-- ui.create {
--     template = I.MWUI.templates.textNormal,
--     layer = 'Windows',
--     type = ui.TYPE.Text,
--     props = {
--         text = 'Hello, world!',
--     },
-- }
-- -- important to copy here
-- local myText = auxUi.deepLayoutCopy(I.MWUI.templates.textNormal)
-- myText.props.textSize = 20
-- I.MWUI.templates.textNormal = myText
-- ui.updateAll()

local templatesMeta = {
    __index = function(self, key)
        return self.__templates[key]
    end,
    __newindex = function(self, key, template)
        local target = self.__templates[key]
        if target == template then
            error("Overriding a template with itself")
        else
            shallowLayoutCopy(template, target)
        end
    end,
}

---
-- @module MWUI
-- @context menu|player
-- @usage require('numidium.interfaces').MWUI
local function TemplateOverrides(templates)
    return setmetatable({
        __templates = util.makeReadOnly(templates),
    }, templatesMeta)
end

---
-- @field [parent=#MWUI] #Templates templates
local templates = {}

---
-- Container that adds padding around its content.
-- @field [parent=#Templates] numidium.ui#Template padding

---
-- Standard spacing interval
-- @field [parent=#Templates] numidium.ui#Template interval
require('scripts.numidium.mwui.space')(templates)

---
-- Standard rectangular borders
-- @field [parent=#Templates] numidium.ui#Template borders

---
-- Container wrapping the content with borders
-- @field [parent=#Templates] numidium.ui#Template box

---
-- Same as box, but with a semi-transparent background
-- @field [parent=#Templates] numidium.ui#Template boxTransparent

---
-- Same as box, but with a solid background
-- @field [parent=#Templates] numidium.ui#Template boxSolid

---
-- Expanding vertical line
-- @field [parent=#Templates] numidium.ui#Template verticalLine

---
-- Expanding horizontal line
-- @field [parent=#Templates] numidium.ui#Template horizontalLine

---
-- Standard rectangular borders
-- @field [parent=#Templates] numidium.ui#Template bordersThick

---
-- Container wrapping the content with borders
-- @field [parent=#Templates] numidium.ui#Template boxThick

---
-- Same as box, but with a semi-transparent background
-- @field [parent=#Templates] numidium.ui#Template boxTransparentThick

---
-- Same as box, but with a solid background
-- @field [parent=#Templates] numidium.ui#Template boxSolidThick

---
-- Expanding vertical line
-- @field [parent=#Templates] numidium.ui#Template verticalLineThick

---
-- Expanding horizontal line
-- @field [parent=#Templates] numidium.ui#Template horizontalLineThick
require('scripts.numidium.mwui.borders')(templates)

---
-- Standard "sand" colored text
-- @field [parent=#Templates] numidium.ui#Template textNormal

---
-- Header white colored text
-- @field [parent=#Templates] numidium.ui#Template textHeader

---
-- Standard "sand" colored multiline text
-- @field [parent=#Templates] numidium.ui#Template textParagraph
require('scripts.numidium.mwui.text')(templates)

---
-- Single line text input
-- @field [parent=#Templates] numidium.ui#Template textEditLine

---
-- Multiline text input
-- @field [parent=#Templates] numidium.ui#Template textEditBox
require('scripts.numidium.mwui.textEdit')(templates)

---
-- Shades its children and makes them uninteractible
-- @field [parent=#Templates] numidium.ui#Template disabled
require('scripts.numidium.mwui.filters')(templates)

---
-- Interface version
-- @field [parent=#MWUI] #number version
local interface = {
    version = 0,
    templates = TemplateOverrides(templates),
}

return {
    interfaceName = "MWUI",
    interface = interface,
}
