local Services = Numidium.Services
local Keywords = require('scripts.numidium-v2.morrowind.keywords')
local FontService = Services.FontService
local Alignment = Numidium.Enum.Alignment
local alignments = {left = Alignment.Start, center = Alignment.Center, right = Alignment.End}
local black = Numidium.Colors:FromRGB(0, 0, 0)
local lineHeight = 16

local Document = {}
Document.__index = Document

local function RecordName(collection, id)
    local record = id and id ~= '' and collection:Get(id)
    return if record then record.Name else id or ''
end

local function PlayerValues(actor)
    local records = Numidium.Morrowind.Records
    local profile = actor.Morrowind
    local race = actor:GetAttribute('Race') or (profile and profile.RaceId)
    local class = actor:GetAttribute('Class') or (profile and profile.ClassId)

    return {
        pcname = actor.Name,
        pcrace = RecordName(records.Races, race),
        pcclass = RecordName(records.Classes, class),
    }
end

local function GetArtwork(source, width, height)
    local path = source:lower():gsub('\\', '/')

    if path:sub(1, 6) == 'img://' then
        path = path:sub(7)
        return if Services.VFSService.FileExists(path) then path else nil
    end

    local name = path:gsub('^bookart/', ''):gsub('^textures/', '')
    local stem, extension = name:match('^(.*)(%.[^./]+)$')
    stem = stem or name

    for _, suffix in ipairs({'', '_' .. width .. '_' .. height}) do
        for _, folder in ipairs({'bookart/', 'textures/'}) do
            for _, format in ipairs({'.dds', extension or '.tga'}) do
                local candidate = folder .. stem .. suffix .. format

                if Services.VFSService.FileExists(candidate) then
                    return candidate
                end
            end
        end
    end
end

local function ParseAttributes(tag)
    local attributes = {}

    for key, _, value in tag:gmatch([[(%w+)%s*=%s*(["'])(.-)%2]]) do
        attributes[key:lower()] = value
    end

    for key, value in tag:gmatch([[(%w+)%s*=%s*([^%s"'<>]+)]]) do
        attributes[key:lower()] = value
    end

    return attributes
end

function Document.Blank(width, height)
    local self = setmetatable({}, Document)
    self.Width = width
    self.PageHeight = height
    self.Pages = {}
    self.Alignment = Alignment.Start
    self.Buffer = {}

    local fonts = FontService:GetFonts()
    self.DefaultFont = if table.find(fonts, 'Journalbook DefaultFont') then 'Journalbook DefaultFont' else 'Default'
    self.ScrollFont = if table.find(fonts, 'Journalbook ScrollFont') then 'Journalbook ScrollFont' else self.DefaultFont
    self.Font = self.DefaultFont
    self.Color = black

    self:NewPage()
    return self
end

function Document.new(record, actor)
    local self = Document.Blank(if record.IsScroll then 390 else 250, if record.IsScroll then math.huge else 328)
    self.Values = PlayerValues(actor)
    self:Parse(record.Text)

    return self
end

function Document:NewPage()
    self.Page = {Height = 0, Rows = {}}
    table.insert(self.Pages, self.Page)
end

function Document:AddRow(row)
    if self.Page.Height + row.Height > self.PageHeight then
        self:NewPage()
    end

    if self.Page.Height == 0 and row.Text == '' then
        return
    end

    row.Alignment = self.Alignment
    self.Page.Height += row.Height
    table.insert(self.Page.Rows, row)
end

function Document:FlushText()
    local text = table.concat(self.Buffer)
    table.clear(self.Buffer)

    if text == '' then
        return
    end

    -- A block already ends its last line. Keep any additional paragraph spacing.
    text = text:gsub('\n$', ''):gsub('%%(%w+)', function(key)
        return self.Values[key:lower()]
    end)

    local wrapped = FontService:WrapText(text, self.Width, {Font = self.Font, TextSize = lineHeight})

    for _, line in ipairs(string.split(wrapped, '\n')) do
        self:AddRow({Text = line, Font = self.Font, Color = self.Color, Height = lineHeight})
    end
end

-- Store one range per page instead of retaining a widget row and link resolver per line.
-- Journal history can span thousands of pages, but only one spread is visible at a time.
function Document:Paragraph(text, color, topics, activate)
    text = Keywords.Normalize(text)
    local wrapped = FontService:WrapText(text, self.Width, {Font = self.Font, TextSize = lineHeight})
    local lines = string.split(wrapped, '\n')
    local first = 1

    while first <= #lines do
        if self.Page.Height + lineHeight > self.PageHeight then
            self:NewPage()
        end
        if self.Page.Height == 0 and lines[first] == '' then
            first += 1
            continue
        end
        local count = math.min(#lines - first + 1, math.floor((self.PageHeight - self.Page.Height) / lineHeight))
        self:AddRow({
            Text = text, FirstLine = first, Font = self.Font, Color = color,
            Height = count * lineHeight, Topics = topics, Activate = activate,
        })
        self.Page.HasParagraphs = true
        first += count
    end
end

function Document.VisibleRows(page, width)
    if not page.HasParagraphs then
        return page.Rows
    end

    local rows = {}
    for _, row in page.Rows do
        if not row.FirstLine then
            table.insert(rows, row)
            continue
        end
        local wrapped = FontService:WrapText(row.Text, width, {Font = row.Font, TextSize = lineHeight})
        local lines = string.split(wrapped, '\n')
        local matches = row.Topics and Keywords.Find(row.Text, row.Topics)
        local spans = if matches and #matches > 0 then Keywords.Lines(row.Text, wrapped, matches, row.Topics) else nil

        for index = row.FirstLine, row.FirstLine + row.Height / lineHeight - 1 do
            table.insert(rows, {
                Text = lines[index], Font = row.Font, Color = row.Color, Height = lineHeight,
                Alignment = row.Alignment, Activate = row.Activate, Spans = spans and spans[index],
            })
        end
    end
    return rows
end

function Document:AddImage(attributes)
    local source = attributes.src

    if not source or source == '' then
        return
    end

    local width = math.clamp(math.floor(tonumber(attributes.width) or 50), 1, 65535)
    local height = math.clamp(math.floor(tonumber(attributes.height) or 50), 1, 65535)
    local image = GetArtwork(source, width, height)

    if image then
        local scale = math.min(1, self.Width / width, self.PageHeight / height)

        self:AddRow({
            Source = image,
            Width = math.max(1, math.round(width * scale)),
            Height = math.max(1, math.round(height * scale)),
        })
    end
end

function Document:SetFont(attributes)
    if attributes.face then
        self.Font = if attributes.face:lower() == 'daedric' then self.ScrollFont else self.DefaultFont
    end

    local hex = attributes.color and attributes.color:match('^#?(%x%x%x%x%x%x)$')

    if hex then
        self.Color = Numidium.Colors:FromHex('#' .. hex)
    end
end

function Document:HandleTag(tag)
    local name = tag:lower():match('^%s*(/?%w+)')

    if name == 'br' or name == 'p' then
        table.insert(self.Buffer, if name == 'br' then '\n' else '\n\n')
        self.IgnoreLineEndings = true
        return
    end

    self:FlushText()

    if name == 'div' then
        local align = ParseAttributes(tag).align
        if align then
            self.Alignment = alignments[align:lower()] or self.Alignment
        end
    elseif name == '/div' then
        self.Alignment = Alignment.Start
    elseif name == 'font' then
        self:SetFont(ParseAttributes(tag))
    elseif name == '/font' then
        self.Font = self.DefaultFont
        self.Color = black
    elseif name == 'img' then
        self:AddImage(ParseAttributes(tag))
    elseif name == 'pagebreak' and self.PageHeight ~= math.huge then
        self:NewPage()
        self.IgnoreLineEndings = true
    end
end

function Document:Parse(text)
    text = text:gsub('\r', ''):gsub('%[pagebreak%]', '<pagebreak>')
    self.IgnoreLineEndings = true

    local start = 1

    while start <= #text do
        local first, last, tag = text:find('<([^<>]*)>', start)
        local plain = text:sub(start, if first then first - 1 else #text)

        if self.IgnoreLineEndings then
            plain = plain:gsub('^\n+', '')
        end

        if plain ~= '' then
            table.insert(self.Buffer, plain)
            self.IgnoreLineEndings = false
        end

        if not first then
            break
        end

        self:HandleTag(tag)
        start = last + 1
    end

    self:FlushText()

    if self.Page.Height == 0 and #self.Pages > 1 then
        table.remove(self.Pages)
    end
end

return table.freeze(Document)
