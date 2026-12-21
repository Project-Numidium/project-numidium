-- Ambient Hello lines are independent of the Greeting dialogue opened by activation.
local Greetings = {}
Greetings.__index = Greetings

local checkInterval = 0.25
local requiredChecks = 2
local allowedPackages = {Idle = true, Wander = true, Travel = true}

function Greetings.new(native, detection, settings)
    local self = setmetatable({}, Greetings)
    self.Native = native
    self.Detection = detection
    self.Multiplier = settings.igreetdistancemultiplier or 6
    self.ResetDistance = settings.fgreetdistancereset or 512
    self.Duration = settings.igreetduration or 4
    self.Elapsed = 0
    self.BaseHello = setmetatable({}, {__mode = 'k'})
    self.Encounters = {}
    self.Speaking = {}

    return self
end

function Greetings:GetRange(speaker)
    local hello = speaker:GetAttribute('Hello')

    if not hello then
        if not self.BaseHello[speaker] then
            self.BaseHello[speaker] = self.Native.Stats(speaker).Hello or 0
        end

        hello = self.BaseHello[speaker]
    end

    return hello * self.Multiplier
end

function Greetings:CanGreet(speaker)
    return allowedPackages[speaker:GetAttribute('Package') or 'Idle']
        and not self.Native.IsReturning(speaker)
        and not speaker:GetAttribute('Dead') and not speaker:GetAttribute('Disabled')
        and not speaker:GetAttribute('InCombat') and not speaker:GetAttribute('Pursuing')
        and not speaker:GetAttribute('KnockedDown') and not speaker:GetAttribute('Stagger')
        and not speaker.IsSwimming
end

-- Dialogue and paralysis interrupt the gesture without starting a new encounter.
function Greetings.IsBusy(speaker)
    return speaker:GetAttribute('ConversationTarget') or (speaker:GetAttribute('Paralyze') or 0) > 0
end

function Greetings:CheckSpeaker(speaker, listeners, encounters)
    local range = self:GetRange(speaker)

    if range <= 0 or not self:CanGreet(speaker) then
        return
    end

    local previous = self.Encounters[speaker]
    local busy = self.Speaking[speaker] or Greetings.IsBusy(speaker)
    local closest = math.huge
    local target

    for actor in listeners do
        local distance = (actor.Position - speaker.Position).Magnitude
        local encounter = previous and previous[actor]

        -- Some creatures have a Hello radius larger than the normal reset distance.
        if distance > range and (not encounter or distance >= self.ResetDistance) then
            continue
        end

        if not self.Detection:SharesSpace(speaker, actor) then
            continue
        end

        encounter = encounter or {Checks = 0}
        encounters[speaker] = encounters[speaker] or {}
        encounters[speaker][actor] = encounter

        if encounter.Done or busy or distance > range or actor:GetAttribute('Dead')
            or self.Detection.IsMagicallyHidden(actor) or not self.Detection:CanSee(speaker, actor, distance) then
            continue
        end

        encounter.Checks += 1

        if encounter.Checks >= requiredChecks and (distance < closest or (distance == closest and actor.Id < target.Id)) then
            closest = distance
            target = actor
        end
    end

    if target then
        -- A silent INFO consumes the encounter too. Do not reroll every quarter second.
        encounters[speaker][target].Done = true

        if self.Native.Say(speaker, target, 'hello', listeners[target]) then
            self.Speaking[speaker] = {Target = target, Remaining = self.Duration}
            speaker:SetAttribute('Greeting', true, true)
            self.Native.StopMoving(speaker)
        end
    end
end

function Greetings:CheckNearby(actors, players)
    local listeners = {}
    local encounters = {}

    for _, actor in players do
        listeners[actor] = self.Native.PlayerForActor(actor)
    end

    for _, speaker in actors do
        if speaker.ClassName ~= 'Actor' then
            self:CheckSpeaker(speaker, listeners, encounters)
        end
    end

    -- Forget unloaded actors and disconnected listeners without persisting greeting timers.
    self.Encounters = encounters
end

function Greetings:Step(delta, actors, players)
    self.Elapsed += delta

    if self.Elapsed >= checkInterval then
        self.Elapsed %= checkInterval
        self:CheckNearby(actors, players)
    end

    for speaker, speech in self.Speaking do
        local target = speech.Target
        local listeners = self.Encounters[speaker]

        if not speaker.IsValid or not target.IsValid or not listeners or not listeners[target]
            or speech.Remaining <= 0 or not self:CanGreet(speaker) or Greetings.IsBusy(speaker) then
            self.Speaking[speaker] = nil

            if speaker.IsValid then
                speaker:SetAttribute('Greeting', nil, true)
            end
        else
            speech.Remaining -= delta
            self.Native.FaceTarget(speaker, target, delta)
        end
    end
end

return Greetings
