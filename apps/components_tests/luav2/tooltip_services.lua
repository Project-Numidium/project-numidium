-- Deterministic screen metrics and services for the actual CLIENT tooltip modules.
local function Widget()
    return {
        AbsoluteSize = {X = 800, Y = 100},
        BringToFront = function(self) self.Raised = true end,
        Destroy = function(self) self.Destroyed = true end,
    }
end

local function Tooltip()
    return {
        Root = Widget(),
        Content = Widget(),
        Background = Widget(),
        PlaceAbove = function(self, top) self.Top = top end,
        Show = function(self) self.Shown = true end,
        Hide = function(self) self.Top = nil end,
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
    LayoutVector = {new = Vector},
    Insets = {new = Vector},
    Frame = {new = Widget},
    Flex = {new = Widget},
    Grid = {new = Widget},
    GridTrack = {Fraction = Widget},
    ImageLabel = {new = Widget},
    TextLabel = {new = Widget},
    Morrowind = {Constants = {}, Label = {new = Widget}, Tooltip = {new = Tooltip}},
}

return {
    UI = ui,
    Vector3 = {new = function(x, y, z) return {X = x, Y = y, Z = z} end},
    Watch = Watch,
    Colors = {FromHex = function(_, hex) return hex end},
    Enum = {Alignment = {}, Justification = {}, FlexDirection = {}},
    Morrowind = {
        Enum = Numidium.Morrowind.Enum,
        Records = {
            MagicEffects = Collection(), Spells = Collection(), GameSettings = Collection(),
            Cells = Collection(), Regions = Collection(), Factions = Collection(),
        },
    },
    Services = {
        SettingsService = {Gameplay = {HighlightOwnedItems = true, ShowOwned = 3, ShowMeleeInfo = true, GetChangedSignal = Watch}},
        L10NService = {
            GetContext = function() return function(name) return name end end,
            GetGameString = function(_, key, fallback) return fallback end,
        },
        FontService = {MeasureText = function(_, text) return {X = #text * 8} end},
        InventoryViewService = {ResolveIcon = function(_, path) return path end},
        PlayerService = {
            LocalPlayer = {
                IsValid = true,
                GetPropertyChangedSignal = Watch,
                Actor = {GetAttributeChangedSignal = Watch, GetPropertyChangedSignal = Watch},
            },
        },
        UIService = {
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
