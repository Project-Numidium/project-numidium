--- Application CLIENT loading state. Read the current fields from event callbacks.
export type LoadingService = {
    --- Whether the application was started with skip-menu enabled.
    SkipMenu: boolean,
    --- Keep startup rendering until this non-looping video ends, fails or is destroyed.
    --- LoadingFrame can set a new Source on the same video when playback ends or fails to play a sequence.
    --- Call once before the first loading frame with a direct child of the loading UI.Root.
    WaitForStartupVideo: (self: LoadingService, video: VideoFrame) -> (),
    IsLoading: boolean,
    Stage: LoadingStage,
    --- Fraction of work completed in the current loading operation.
    Progress: number,
    Label: string,
    FileName: string?,
    --- Seconds since loading began.
    Elapsed: number,
    --- Captured scene during in-game loads. Absent when the script should draw splash artwork.
    Background: ImageResource?,
    CenterPanel: boolean,
    StretchBackground: boolean,
    LoadingStarted: Signal<>,
    --- Fires on the first loading frame and when the displayed status changes.
    ProgressChanged: Signal<>,
    --- Runs even during blocking loads. Receives elapsed seconds.
    LoadingFrame: Signal<number>,
    LoadingFinished: Signal<>,
    --- Call before attaching widgets. This script's UI.Root will only render during loading.
    UseLoadingLayer: (self: LoadingService) -> (),
}
