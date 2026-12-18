declare extern type Cell extends Object with
    --- SERVER queries against this cell's solid geometry, when loaded.
    Physics: PhysicsService?
end
