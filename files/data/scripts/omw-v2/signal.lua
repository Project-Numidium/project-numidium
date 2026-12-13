--- Keep firing and destruction private to the producer
-- Only "Event" is exposed here
local Signal = {}
Signal.__index = Signal

function Signal.new()
    local self = setmetatable({ Listeners = {}, Destroyed = false }, Signal)

    self.Event = table.freeze({
        Connect = function(_, Callback)
            return self:Connect(Callback)
        end,
    })

    return self
end

function Signal:Connect(Callback)
    assert(not self.Destroyed, 'Signal was destroyed')
    assert(type(Callback) == 'function', 'Expected a callback')

    local Listener = { Callback = Callback }
    table.insert(self.Listeners, Listener)

    return table.freeze({
        Disconnect = function()
            if not Listener.Callback then return end
            Listener.Callback = nil
            table.remove(self.Listeners, table.find(self.Listeners, Listener))
        end,
    })
end

function Signal:Fire(...)
    -- New connections wait for the next dispatch. Disconnected listeners are skipped.
    local FirstError
    for _, Listener in table.clone(self.Listeners) do
        if Listener.Callback then
            local Success, Message = pcall(Listener.Callback, ...)
            if not Success and not FirstError then
                FirstError = tostring(Message)
            end
        end
    end

    if FirstError then
        error(FirstError, 0)
    end
end

function Signal:Destroy()
    self.Destroyed = true
    for _, Listener in self.Listeners do
        Listener.Callback = nil
    end
    table.clear(self.Listeners)
end

return table.freeze(Signal)
