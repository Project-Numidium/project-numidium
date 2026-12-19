export type InteractionPage = {
    Prompt: string?,
    Speaker: Actor?,
    Target: WorldObject?,
    Text: string,
    Revision: number,
    Options: {string},
    CanClose: boolean,
    --- Private metadata supplied by the SERVER handler for this page.
    Data: {[string]: boolean | number | string},
}
