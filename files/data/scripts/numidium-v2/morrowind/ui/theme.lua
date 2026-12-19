local constants = table.freeze({
    TextColor = Numidium.Colors:FromRGB(202, 165, 96),
    ProgressBarColor = Numidium.Colors:FromRGB(0, 160, 163),
})

return table.freeze({
    Constants = constants,
    Cursors = require('scripts.numidium-v2.morrowind.ui.components.cursors'),
    TitledWindow = require('scripts.numidium-v2.morrowind.ui.components.titled_window'),
    Tooltip = require('scripts.numidium-v2.morrowind.ui.components.tooltip'),
    MessageBox = require('scripts.numidium-v2.morrowind.ui.components.message_box'),
    MessageModal = require('scripts.numidium-v2.morrowind.ui.components.message_modal'),
    Dropdown = require('scripts.numidium-v2.morrowind.ui.components.dropdown'),
    ScrollPanel = require('scripts.numidium-v2.morrowind.ui.components.scroll_panel'),
    Button = require('scripts.numidium-v2.morrowind.ui.components.button'),
    ListItem = require('scripts.numidium-v2.morrowind.ui.components.list_item'),
    DropdownButton = require('scripts.numidium-v2.morrowind.ui.components.dropdown_button'),
    Label = require('scripts.numidium-v2.morrowind.ui.components.label'),
    Slider = require('scripts.numidium-v2.morrowind.ui.components.slider'),
    Box = require('scripts.numidium-v2.morrowind.ui.components.box'),
    Panel = require('scripts.numidium-v2.morrowind.ui.components.panel'),
})
