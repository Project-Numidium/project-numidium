--- SERVER only.
export type NavigationService = {
    --- True only for active placements with authored links, including disabled links.
    HasLinkedPoints: (self: NavigationService, placement: Object) -> boolean,
    --- Server only. Returns false if the placement has no active linked navigation points.
    SetLinkedPathPointsEnabled: (self: NavigationService, placement: Object, enabled: boolean) -> boolean,
}
