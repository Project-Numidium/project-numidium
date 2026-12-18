local constants = table.freeze({
    TextColor = OpenMW.Colors:FromRGB(202, 165, 96),
    ProgressBarColor = OpenMW.Colors:FromRGB(0, 160, 163),
})

return table.freeze({
    Constants = constants,
    Cursors = require('scripts.omw-v2.morrowind.ui.components.cursors'),
    TitledWindow = require('scripts.omw-v2.morrowind.ui.components.titled_window'),
    Tooltip = require('scripts.omw-v2.morrowind.ui.components.tooltip'),
    MessageBox = require('scripts.omw-v2.morrowind.ui.components.message_box'),
    MessageModal = require('scripts.omw-v2.morrowind.ui.components.message_modal'),
    Dropdown = require('scripts.omw-v2.morrowind.ui.components.dropdown'),
    ScrollPanel = require('scripts.omw-v2.morrowind.ui.components.scroll_panel'),
    Button = require('scripts.omw-v2.morrowind.ui.components.button'),
    ListItem = require('scripts.omw-v2.morrowind.ui.components.list_item'),
    DropdownButton = require('scripts.omw-v2.morrowind.ui.components.dropdown_button'),
    Label = require('scripts.omw-v2.morrowind.ui.components.label'),
    Slider = require('scripts.omw-v2.morrowind.ui.components.slider'),
    Box = require('scripts.omw-v2.morrowind.ui.components.box'),
    Panel = require('scripts.omw-v2.morrowind.ui.components.panel'),
})
