local Document = require('scripts.numidium-v2.morrowind.ui.reader.document')
local Reader = require('scripts.numidium-v2.morrowind.ui.reader.reader')
local Dialogue = require('scripts.numidium-v2.morrowind.ui.dialogue')
local books = Numidium.Morrowind.Records.Books
local services = Numidium.Services
local library = books:GetAll()
local frames = 0
local choice
local reader
local actor = services.PlayerService.LocalPlayer.Actor
local dialogue = Dialogue.new()
local book

dialogue:Mount()

local pickups = 0

services.InventoryService.ItemsAcquired:Connect(function(event)
    if event.Action == 'Pickup' then
        pickups += 1
        assert(event.Items[1].Record == book.Record and event.Items[1].Count == 1)
    end
end)

local function Open(record, canTake)
    if reader then
        reader:Destroy()
    end

    local page = {Target = {Record = record}, Options = if canTake then {'Take'} else {}}
    reader = Reader.new(page, function(index)
        choice = index
        return true
    end)
end

local function CheckPaper(width, height)
    local x, y = Numidium.UI.GetViewportSize()
    local ratio = math.min(x / 600, y / 520)
    local size = reader.Paper.AbsoluteSize

    assert(math.abs(size.X - width * ratio) <= 1 and math.abs(size.Y - height * ratio) <= 1,
        'Unexpected paper dimensions ' .. size.X .. ' x ' .. size.Y)
    assert(reader.Take.AbsoluteSize.X > 0 and reader.Close.AbsoluteSize.Y > 0)

    return ratio
end

local function CheckDocument(record)
    local document = Document.new(record, actor)
    local images = 0

    for _, page in document.Pages do
        assert(page.Height <= document.PageHeight, record.RecordId)

        for _, row in page.Rows do
            if row.Source then
                images += 1
                assert(row.Width <= document.Width)
            end
        end
    end

    local _, expected = record.Text:lower():gsub('<img ', '')
    assert(images == expected, 'Missing artwork for ' .. record.RecordId)
end

services.RunService.PreRender:Connect(function()
    frames += 1

    -- Spread the full Morrowind book catalog across frames.
    for index = frames * 2 - 1, math.min(frames * 2, #library) do
        CheckDocument(library[index])
    end

    if frames == 2 then
        Open(assert(books:Get('chargen statssheet')), true)
    elseif frames == 45 then
        assert(reader.Take.Visible and reader.Scroll and reader.Close.Visible)
        local page = reader.Document.Pages[1]
        CheckPaper(512, 372)
        assert(reader.ScrollPage.AbsoluteSize.Y <= reader.Scroll.Root.AbsoluteSize.Y and #page.Rows > 5)
        assert(not reader.Scroll.Root:FindFirstDescendantByName('VerticalScrollbar').Visible)

        for _, row in page.Rows do
            assert(not row.Text:find('%%PC'))
        end

        reader:TakeItem()
        assert(choice == 1)
        Open(assert(books:Get('bk_firmament')), true)
    elseif frames == 90 then
        assert(reader.First == 1 and not reader.Previous.Visible and reader.Next.Visible)
        assert(reader.LeftNumber.Text == '1' and reader.RightNumber.Text == '2')
        local ratio = CheckPaper(728, 398)
        assert(math.abs(reader.Left.AbsoluteSize.X - 250 * ratio) <= 1 and reader.Left.AbsoluteSize.Y <= math.round(328 * ratio))
        reader:Turn(1)
    elseif frames == 135 then
        assert(reader.First == 3 and reader.Previous.Visible)
        assert(reader.Document.Pages[3].Rows[1].Source:lower():find('firmament_warrior'))
        reader:Turn(-1)
        assert(reader.First == 1 and not reader.Previous.Visible)

        Open({IsScroll = true, Text = string.rep('A long scroll<br>', 50)}, false)
    elseif frames == 165 then
        assert(not reader.Take.Visible and reader.Scroll.Content.AbsoluteSize.Y > reader.Scroll.Root.AbsoluteSize.Y)
        assert(reader.Scroll.Root:FindFirstDescendantByName('VerticalScrollbar').Visible)
        reader:OnKeyDown('PageDown')
        local x, y = reader.Scroll.GetPosition()
        assert(x == 0 and y > 0)
        reader:Destroy()
        for _, item in actor.Inventory:GetItems() do
            if item:IsA('Book') and item.Record.RecordId == 'bk_firmament' then
                book = item
                break
            end
        end

        assert(book, 'Missing test book')
        assert(services.InventoryService:Request('Drop', book))
    elseif frames == 195 then
        assert(book.Parent == actor.Parent, 'Book was not dropped')
        assert(services.InventoryService:Request('Pickup', book))
    elseif frames == 225 then
        assert(dialogue.Prompt and dialogue.Prompt.CanTake, 'No world reader')
        assert(book.Parent == actor.Parent)
        assert(dialogue:Choose(0))
    elseif frames == 255 then
        assert(not dialogue.Prompt and book.Parent == actor.Parent and pickups == 0)
        assert(services.InventoryService:Request('Pickup', book))
    elseif frames == 285 then
        dialogue.Prompt:TakeItem()
    elseif frames == 315 then
        assert(not dialogue.Prompt and book.Parent == actor.Inventory and pickups == 1)
        assert(services.InventoryService:Request('Use', book))
    elseif frames == 345 then
        assert(dialogue.Prompt and not dialogue.Prompt.Take.Visible, 'Inventory books must be read-only')
        assert(dialogue:Choose(0))
    elseif frames == 375 then
        assert(not dialogue.Prompt and book.Parent == actor.Inventory and pickups == 1)
        assert(frames * 2 >= #library)
        print('READER_PASSED', #library)
    end
end)
