
-- Run in the application's loading script so the check sees its actual UI.Root.
local LoadingService = OpenMW.Services.LoadingService
local panel = assert(OpenMW.UI.Root:FindFirstDescendantByName('MessageBox'))
local video = OpenMW.UI.Root:FindFirstChildByName('StartupVideo')

if video then
    local played = false

    LoadingService.LoadingFrame:Connect(function()
        if video.PlaybackState == 'Playing' then
            played = true
        end
    end, video)

    OpenMW.Services.RunService.ContentLoaded:Connect(function()
        assert(played, 'Startup video did not run while loading content')
    end)
end

LoadingService.ProgressChanged:Connect(function()
    if LoadingService.Stage == OpenMW.Enum.LoadingStage.Ready then
        assert(LoadingService.Progress == 1)
        assert(panel.AbsoluteSize.X >= 300 and panel.AbsoluteSize.Y == 48)
        assert(panel:FindFirstDescendantByName('Background'))
        print('LOADING_PANEL_READY')
    end
end)
