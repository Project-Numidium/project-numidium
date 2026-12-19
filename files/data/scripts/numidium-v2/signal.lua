--- Keep firing and destruction private to the producer
-- Only "Event" is exposed here
local Signal = {}
Signal.__index = Signal

function Signal.new()
    local self = setmetatable({ Listeners = {}, Destroyed = false }, Signal)

    self.Event = table.freeze({
        Connect = function(_, callback)
            return self:Connect(callback)
        end,
    })

    return self
end

function Signal:Connect(callback)
    assert(not self.Destroyed, 'Signal was destroyed')
    assert(type(callback) == 'function', 'Expected a callback')

    local listener = { Callback = callback }
    table.insert(self.Listeners, listener)

    return table.freeze({
        Disconnect = function()
            if not listener.Callback then
                return
            end

            listener.Callback = nil
            table.remove(self.Listeners, table.find(self.Listeners, listener))
        end,
    })
end

function Signal:Fire(...)
    -- New connections wait for the next dispatch. Disconnected listeners are skipped.
    local firstError

    for _, listener in table.clone(self.Listeners) do
        if listener.Callback then
            local success, message = pcall(listener.Callback, ...)

            if not success and not firstError then
                firstError = tostring(message)
            end
        end
    end

    if firstError then
        error(firstError, 0)
    end
end

function Signal:Destroy()
    self.Destroyed = true

    for _, listener in self.Listeners do
        listener.Callback = nil
    end

    table.clear(self.Listeners)
end

return table.freeze(Signal)
