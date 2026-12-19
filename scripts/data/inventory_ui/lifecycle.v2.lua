local Services = Numidium.Services
local LoadingService = Services.LoadingService
local RunService = Services.RunService

assert(Services.ContentService.HasFile('Morrowind.esm'))
assert(Services.VFSService and Numidium.UI.Morrowind.MessageBox)
assert(not Services.MenuService and not Services.NetworkService)

local contentLoaded = false
local loading = false
local progress = false
local frames = 0
local entered = false

LoadingService.LoadingStarted:Connect(function()
    assert(not loading and LoadingService.IsLoading)
    loading = true
    progress = false
end)

LoadingService.ProgressChanged:Connect(function()
    assert(loading and LoadingService.Progress >= 0 and LoadingService.Progress <= 1)
    assert(LoadingService.Stage.Name)
    progress = true
end)

LoadingService.LoadingFrame:Connect(function(elapsed)
    assert(progress and loading and elapsed == LoadingService.Elapsed)
    frames += 1
end)

LoadingService.LoadingFinished:Connect(function()
    assert(loading and progress and not LoadingService.IsLoading)
    loading = false
end)

RunService.ContentLoaded:Connect(function()
    assert(not contentLoaded and Services.L10NService and Services.SoundService and not Services.MenuService)
    contentLoaded = true
end)

RunService.EngineReady:Connect(function()
    assert(contentLoaded and not loading and Services.NetworkService and Services.MenuService)
    print('CLIENT_READY')
end)

RunService.WorldEntered:Connect(function()
    assert(not entered and frames > 0)
    entered = true
end)

RunService.WorldLeft:Connect(function()
    assert(entered)
    entered = false
    print('CLIENT_WORLD_LEFT')
end)
