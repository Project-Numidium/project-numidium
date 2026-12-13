export type Rebind = { Finished: Signal<"Applied" | "Cancelled">, Cancel: (self: Rebind) -> () }
