-- Deterministic screen metrics and services for the actual CLIENT tooltip modules.
local function Widget()
    return {
        AbsoluteSize = {X = 800, Y = 100},
        AbsolutePosition = {X = 0, Y = 0},
        BringToFront = function(self) self.Raised = true end,
        Destroy = function(self) self.Destroyed = true end,
    }
end

local function Collection()
    return {Get = function(self, id) return self[id] end}
end

local function Vector(xScale, xOffset, yScale, yOffset)
    return {X = xOffset, Y = yOffset}
end

local function Signal()
    return {
        Connect = function(self, handler)
            self.Handler = handler
            return {Disconnect = function() self.Handler = nil end}
        end,
    }
end

local function Watch(object, key)
    object.Signals = object.Signals or {}
    object.Signals[key] = object.Signals[key] or Signal()
    return object.Signals[key]
end

local ui = {
    new = Widget,
    Root = Widget(),
    GetViewportSize = function() return 800, 600 end,
    LayoutVector = {new = Vector},
    Insets = {new = Vector},
    Frame = {new = Widget},
    Flex = {new = Widget},
    Grid = {new = Widget},
    GridTrack = {Fraction = Widget},
    ImageLabel = {new = Widget},
    TextLabel = {new = Widget},
    Morrowind = {},
}

return {
    UI = ui,
    Vector3 = {new = function(x, y, z) return {X = x, Y = y, Z = z} end},
    Watch = Watch,
    Colors = {
        FromHex = function(_, hex) return hex end,
        FromRGB = function(_, r, g, b) return string.format('#%02x%02x%02x', r, g, b) end,
    },
    Enum = {Alignment = {}, Justification = {}, FlexDirection = {}},
    Morrowind = {
        Enum = Numidium.Morrowind.Enum,
        Records = {
            MagicEffects = Collection(), Spells = Collection(), GameSettings = Collection(),
            Cells = Collection(), Regions = Collection(), Factions = Collection(),
        },
    },
    MorrowindServices = {
        InventoryViewService = {ResolveIcon = function(_, path) return path end},
    },
    Services = {
        SettingsService = {
            Gameplay = {HighlightOwnedItems = true, ShowOwned = 3, ShowMeleeInfo = true, GetChangedSignal = Watch},
            Interface = {TooltipDelay = 1},
        },
        UserInputService = {FocusLost = Signal()},
        L10NService = {
            GetFallbackString = function() return '' end,
            GetContext = function() return function(name) return name end end,
            GetGameString = function(_, key, fallback) return fallback end,
        },
        FontService = {MeasureText = function(_, text) return {X = #text * 8} end},
        PlayerService = {
            LocalPlayer = {
                IsValid = true,
                GetPropertyChangedSignal = Watch,
                Actor = {GetAttributeChangedSignal = Watch, GetPropertyChangedSignal = Watch},
            },
        },
        UIService = {
            GetPointerPosition = function() return 320, 240 end,
            IsInputCaptured = function(self) return self.Captured end,
            IsHUDVisible = function(self) return not self.Hidden end,
            IsNativeUIActive = function(self) return self.Native end,
            IsFullHelpEnabled = function(self) return self.Debug end,
            SetCrosshairHighlighted = function(self, value) self.Highlight = value end,
        },
        PlayerControlService = {GetFocusObject = function(self) return self.Focus end, FocusChanged = Signal()},
        RenderService = {ViewportPointFromWorld = function(_, top) return {Y = top.Z} end},
        RunService = {PreRender = Signal()},
    },
}
