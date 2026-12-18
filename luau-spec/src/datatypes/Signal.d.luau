export type Signal<Args...> = {
    -- Root is a Widget. Referring to Widget directly creates a cycle through its own signals.
    Connect: (self: Signal<Args...>, callback: (Args...) -> (), owner: typeof(OpenMW.UI.Root)?) -> Connection,
}
