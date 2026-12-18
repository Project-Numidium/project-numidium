export type InteractionViewService = {
    Enable: (self: InteractionViewService) -> (),
    GetRevision: (self: InteractionViewService) -> number,
    GetPage: (self: InteractionViewService) -> InteractionViewPage?,
    Choose: (self: InteractionViewService, revision: number, index: number, hours: number?) -> boolean,
}
