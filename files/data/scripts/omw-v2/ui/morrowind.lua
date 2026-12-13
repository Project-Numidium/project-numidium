local Constants = table.freeze({
    TextColor = OpenMW.Colors:FromRGB(202, 165, 96),
    ProgressBarColor = OpenMW.Colors:FromRGB(0, 160, 163),
})

return table.freeze({
    Constants = Constants,
    Cursors = require('scripts.omw-v2.ui.morrowind.cursors'),
    TitledWindow = require('scripts.omw-v2.ui.morrowind.titled_window'),
    MessageModal = require('scripts.omw-v2.ui.morrowind.message_modal'),
    Dropdown = require('scripts.omw-v2.ui.morrowind.dropdown'),
    ScrollPanel = require('scripts.omw-v2.ui.morrowind.scroll_panel'),
    Button = require('scripts.omw-v2.ui.morrowind.button'),
    ListItem = require('scripts.omw-v2.ui.morrowind.list_item'),
    DropdownButton = require('scripts.omw-v2.ui.morrowind.dropdown_button'),
    Label = require('scripts.omw-v2.ui.morrowind.label'),
    Slider = require('scripts.omw-v2.ui.morrowind.slider'),
    Box = require('scripts.omw-v2.ui.morrowind.box'),
    Panel = require('scripts.omw-v2.ui.morrowind.panel'),
})
