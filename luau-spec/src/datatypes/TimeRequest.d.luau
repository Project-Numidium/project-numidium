export type TimeRequest = {
    Connect: (self: TimeRequest, callback: (source: string) -> boolean) -> Connection,
}
