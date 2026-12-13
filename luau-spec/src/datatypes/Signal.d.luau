export type Signal<Args...> = {
    Connect: (self: Signal<Args...>, callback: (Args...) -> (), owner: Widget?) -> Connection,
}
