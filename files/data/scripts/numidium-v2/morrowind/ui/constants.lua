local FontColor = require('scripts.numidium-v2.morrowind.ui.components.font_color')

return table.freeze({
    TextColor = FontColor('normal', '#caa560'),
    HeaderColor = FontColor('header', '#dfc99f'),
    ProgressBarColor = Numidium.Colors:FromRGB(0, 160, 163),
})
