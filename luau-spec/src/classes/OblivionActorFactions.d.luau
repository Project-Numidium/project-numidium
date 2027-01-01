declare extern type OblivionActorFactions with
    read Disposition: number?
    --- Observe one live field on this component.
    function GetPropertyChangedSignal(self, property: string): Signal<>
    --- Returns -1 for non-members.
    function GetRank(self, factionId: string): number
end
