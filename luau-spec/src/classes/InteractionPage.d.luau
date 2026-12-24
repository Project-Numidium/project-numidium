export type InteractionPage = {
    Prompt: string?,
    Speaker: Actor?,
    --- A SERVER tool handler may return Anchor = actor.Inventory in its page metadata
    --- to keep the interaction open when the initiating stack is consumed.
    Target: WorldObject?,
    Text: string,
    Revision: number,
    Options: {string},
    CanClose: boolean,
    --- Private metadata supplied by the SERVER handler for this page.
    --- Read-only item IDs mapped to the numeric values assigned by the current SERVER page.
    Items: {[string]: number},
    Data: {[string]: boolean | number | string},
}
