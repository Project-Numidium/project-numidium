local Services = Numidium.Services
local SoundService = Services.SoundService
local VFSService = Services.VFSService

local Music = {}
Music.__index = Music

function Music.new()
    local self = setmetatable({}, Music)
    self.Remaining = 0
    self.Tracks = {}

    for _, directory in {'explore', 'battle'} do
        local tracks = {}

        for _, path in VFSService.ListFiles('music/' .. directory .. '/') do
            if path:match('%.mp3$') or path:match('%.ogg$') or path:match('%.wav$') then
                table.insert(tracks, path)
            end
        end

        self.Tracks[directory] = tracks
    end

    return self
end

function Music:Update(delta)
    self.Remaining -= delta

    if self.Remaining > 0 then
        return
    end

    self.Remaining = 1
    local actor = Services.PlayerService.LocalPlayer.Actor
    local playlist = if actor and actor:GetAttribute('InCombat') then 'battle' else 'explore'
    local tracks = self.Tracks[playlist]

    if #tracks > 0 and (self.Current ~= playlist or not SoundService.IsMusicPlaying()) then
        self.Current = playlist
        SoundService.PlayMusic(tracks[math.random(#tracks)])
    end
end

function Music:Mount()
    Services.RunService.PreRender:Connect(function(delta)
        self:Update(delta)
    end)
end

return Music
