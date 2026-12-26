export type InteractionService = {
    --- SERVER. Fires with the player and previous target ID on close, replacement by a different
    --- target, or disconnect. Page updates do not end the interaction. Check player.IsValid before use.
    InteractionEnded: Signal<Player, string>?,
    --- CLIENT. Current private interaction. Watch LocalPlayer's Interaction property for changes.
    GetCurrent: ((self: InteractionService) -> InteractionPage?)?,
    --- CLIENT. Nonblocking speech. Watch LocalPlayer's Speech property for changes.
    GetSpeech: ((self: InteractionService) -> {Revision: number, Speaker: Actor?, File: string, Text: string}?)?,
    --- CLIENT. Report playback completion for the current line.
    FinishSpeech: ((self: InteractionService, revision: number) -> ())?,
    --- CLIENT. Choose a displayed option by index or use zero to close.
    Choose: ((self: InteractionService, revision: number, index: number, response: (string | {string})?) -> boolean)?,
    --- SERVER. During an active page or speech, return true to allow an activation, false to block it,
    --- or nil to defer to the next rule and then the game default. The first boolean wins.
    RegisterActivationRule: ((self: InteractionService, rule: (player: Player, target: Object,
        action: "Activate" | "Open" | "Pickup" | "TakeAll" | "Transfer", page: InteractionPage?,
        speech: {Revision: number, Speaker: Actor?, File: string, Text: string}?) -> boolean?) -> ())?,
    --- SERVER. A new interaction starts at -1. Return nil to end it.
    --- The text and field array are untrusted client input. Validate them against the current page.
    --- The optional Items field grants read-only stack visibility to this player for the page's lifetime.
    --- Tool interactions may set Anchor to the acting character's own inventory to outlive the stack.
    RegisterHandler: ((self: InteractionService, recordId: string,
        handler: (Actor, Actor, number, string, {string}) -> (string?, {string}?,
            {Items: {[Item]: number}?, Anchor: Inventory?, [string]: boolean | number | string | Inventory | {[Item]: number}}?)) -> ())?,
}
