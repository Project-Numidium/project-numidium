export type MenuService = {
    GetFallback: (key: string) -> string,
    NewGame: () -> (),
    --- Leave a private game on the next state update without automatically saving it.
    ReturnToTitle: () -> (),
    IsGameRunning: () -> boolean,
    HasSaves: () -> boolean,
    GetVersion: () -> string,
    Quit: () -> (),
    PlayMusic: (path: string) -> (),
    StopMusic: () -> (),
    IsMusicPlaying: () -> boolean,
}
