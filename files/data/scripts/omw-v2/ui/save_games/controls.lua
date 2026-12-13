local UI = OpenMW.UI
local MorrowindUI = UI.Morrowind
local LocalizeInterface = OpenMW.Services.L10NService.GetContext('Interface')
local LayoutVector = UI.LayoutVector
local Layout = require('scripts.omw-v2.ui.layout')
local GridTrack = UI.GridTrack
local Center = OpenMW.Enum.Alignment.Center

local function CreateLayout(Content)
    local Shell = Layout.Grid(Content, {GridTrack.Fraction(1)},
        {GridTrack.Pixels(24), GridTrack.Pixels(8), GridTrack.Fraction(1), GridTrack.Pixels(8), GridTrack.Pixels(24)},
            UI.Insets.new(8, 6, 8, 6))
    local Header = Layout.Cell(Shell)
    Header.GridRow = 1
    local Body = Layout.Grid(Shell, {GridTrack.Fraction(.54), GridTrack.Fraction(.46)}, {GridTrack.Fraction(1)})
    Body.GridRow = 3
    Body.GridColumnGap = 8
    local Footer = Layout.Row(Shell, 8)
    Footer.Name = 'Footer'
    Footer.GridRow = 5
    Footer.FlexAlignItems = Center
    return Header, Body, Footer
end

local function CreateButton(Container, Name, Caption, Width)
    local Item = MorrowindUI.Button.new({FitWidthToContent = Width == nil})
    Item.Root.Name = Name
    Item.Root.Size = LayoutVector.new(0, Width or 0, 0, 24)
    Item.Root.Parent = Container
    Item.Label.Text = Caption
    return Item
end

local function CreateConfirmation(Window, Content)
    local Modal = MorrowindUI.MessageModal.new(Window.Root, {Width = 440, Height = 112, Background = Content})
    Modal.Root.Name = 'SaveConfirmation'
    local Body = Layout.Grid(Modal.Content,
        {GridTrack.Fraction(1)},
        {GridTrack.Pixels(60), GridTrack.Fraction(1), GridTrack.Pixels(24)},
        UI.Insets.new(8, 4, 8, 6))

    local Message = MorrowindUI.Label.new()
    Message.Name = 'SaveConfirmationText'
    Message.Parent = Body
    Message.TextAlignH, Message.TextAlignV = Center, Center
    local Actions = Layout.Row(Body, 12)
    Actions.GridRow = 3
    Actions.FlexJustifyContent = OpenMW.Enum.Justification.Center
    local Yes = CreateButton(Actions, 'ConfirmSaveAction', LocalizeInterface('Yes'), 70)
    local No = CreateButton(Actions, 'CancelSaveAction', LocalizeInterface('No'), 70)
    local Dismiss = CreateButton(Actions, 'DismissSaveError', LocalizeInterface('OK'), 70)
    local OnYes

    local function CloseConfirmation()
        OnYes = nil
        return Modal.Close()
    end
    Yes.Activated:Connect(function()
        local Callback = OnYes
        if CloseConfirmation() and Callback then Callback() end
    end)
    No.Activated:Connect(CloseConfirmation)
    Dismiss.Activated:Connect(CloseConfirmation)

    return table.freeze({
        Open = function(Caption, Action, ReturnFocus)
            Window.CancelDrag()
            OnYes = Action
            Message.Text = Caption
            Yes.Root.Visible, No.Root.Visible, Dismiss.Root.Visible = Action ~= nil, Action ~= nil, Action == nil
            Modal.Open(if Action then No.Root else Dismiss.Root, ReturnFocus)
        end,
        Close = CloseConfirmation,
        IsOpen = function() return Modal.Root.Visible end,
    })
end

return table.freeze({
    CreateLayout = CreateLayout,
    CreateButton = CreateButton,
    CreateConfirmation = CreateConfirmation,
})
