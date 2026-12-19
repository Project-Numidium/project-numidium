`Numidium.Colors` creates colors for UI properties such as `TextLabel.TextColor` and
`ImageLabel.ColorTint`. Each method returns a fully opaque `Color`.

### Example

```luau
local label = Numidium.UI.TextLabel.new()
label.Text = "Quest updated"
label.TextColor = Numidium.Colors:FromHex("#E6C882")
```

## Member::FromRGB

Use this method when a color picker gives you separate red, green, and blue values.
Each channel must be between 0 and 255, inclusive. An out-of-range value raises an error.

### Example

```luau
local gold = Numidium.Colors:FromRGB(230, 200, 130)
```

## Member::FromHSL

Use hue, saturation, and lightness to create variations of a color. For example,
keep the hue and saturation fixed and increase the lightness for a hover effect.

### Docs::Parameters

#### Parameter::h

Hue in degrees. Any finite value is valid. The hue wraps every 360 degrees,
so `-30` and `330` produce the same hue.

#### Parameter::s

Saturation ranges from 0 (gray) to 1 (fully saturated).

#### Parameter::l

Lightness ranges from 0 (black) to 1 (white).

### Docs::Returns

An opaque color with the requested hue, saturation, and lightness.

### Example

```luau
local normal = Numidium.Colors:FromHSL(42, 0.65, 0.55)
local hovered = Numidium.Colors:FromHSL(42, 0.65, 0.75)
```

## Member::FromHex

Pass a string in `#RRGGBB` format. Each pair of hexadecimal digits represents
one channel. Both uppercase and lowercase letters are valid.

The leading `#` is required. Shorthand colors such as `#FC0` and strings with
an alpha channel such as `#FFCC0080` raise an error.

### Example

```luau
local gold = Numidium.Colors:FromHex("#E6C882")
```
