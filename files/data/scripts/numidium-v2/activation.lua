-- Each SERVER has its own ordered list. The first explicit decision wins.
return function(defaultRule)
    local handlers = {}
    local ActivationService = {}

    function ActivationService:RegisterHandler(handler)
        assert(type(handler) == 'function', 'Expected an activation handler')
        assert(#handlers < 128, 'Too many activation handlers')
        table.insert(handlers, handler)
    end

    local function DecideActivation(request)
        for index = 1, #handlers do
            local decision = handlers[index](request)

            if decision == 'Standard' then
                return defaultRule(request)
            elseif decision == 'Open' or decision == 'Close' or decision == 'Travel' or decision == 'Interact' then
                return 'Standard', decision
            elseif decision ~= nil then
                return decision
            end
        end

        return defaultRule(request)
    end

    return ActivationService.RegisterHandler, DecideActivation
end
