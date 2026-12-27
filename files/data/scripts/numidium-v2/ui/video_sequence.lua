local Services = Numidium.Services
local UserInput = Services.UserInputService

local VideoSequence = {}
VideoSequence.__index = VideoSequence

function VideoSequence.new(video, paths, finished)
    local self = setmetatable({}, VideoSequence)
    self.Video = video
    self.Paths = paths
    self.Index = 0
    self.Finished = finished

    UserInput.KeyDown:Connect(function(event) self:OnInput(event.ScanCodeName) end, video)
    UserInput.GamepadButtonDown:Connect(function(event) self:OnInput(event.ButtonName) end, video)

    return self
end

function VideoSequence:OnInput(key)
    if key == 'Escape' or key == 'start' then
        self:Advance()
    end
end

function VideoSequence:Cancel()
    if self.Playing then
        self.Playing = false
        self.Video.Source = ''
    end
end

function VideoSequence:Play()
    self.Index = 0
    self.Playing = true
    self.Video.Looped = false
    self:Advance()
end

function VideoSequence:Advance()
    if not self.Playing then
        return
    end

    while self.Index < #self.Paths do
        self.Index += 1
        local path = self.Paths[self.Index]

        if Services.VFSService.FileExists(path) then
            self.Video.Source = path
            return
        end

        print('Missing movie', path)
    end

    self.Playing = false
    self.Video.Source = ''
    self.Finished()
end

function VideoSequence:Update()
    if not self.Playing then
        return
    end

    local state = self.Video.PlaybackState

    if state == 'Ended' or state == 'Failed' then
        self:Advance()
    end
end

return table.freeze(VideoSequence)
