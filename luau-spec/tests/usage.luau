--!strict

local words = string.split("one,two")
table.insert(words, "three")
table.insert(words, 1, "zero")
local joined: string = table.concat(words, " ")
local co = coroutine.create(function()
    print(utf8.len(joined), os.date("*t"), math.random(1, #words))
end)
coroutine.resume(co)

local frame: Frame = OpenMW.UI.Frame.new()
local flex: Flex = OpenMW.UI.Flex.new()
frame.Parent = flex
frame.Cursor = OpenMW.Services.CursorService.DefaultCursor

local alignment: Alignment = OpenMW.Enum.Alignment.Center
flex.FlexAlignItems = alignment
local index: number = alignment.Value
print(index)

local connection: Connection = frame.PointerDown:Connect(function(e: InputEvent)
    print(e.X)
end, frame)
connection:Disconnect()

local page: ScriptSettingsPage = OpenMW.UI.ScriptSettingsPage.new()
local pages: { ScriptSettingsPageInfo } = OpenMW.Services.ScriptSettingsService:GetPages()
if #pages > 0 then
    page.PageId = pages[1].Id
end

local service: CursorService = OpenMW.Services.CursorService
local options: CursorOptions = {
    Source = "textures/tx_cursor.dds",
    Size = { X = 32, Y = 32 },
    Hotspot = { X = 7, Y = 0 },
}
service.DefaultCursor = service:RegisterCursor(options)

local size: PixelVector = OpenMW.Services.FontService:MeasureText("test")
print(size.X)
