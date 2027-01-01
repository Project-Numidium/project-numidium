declare extern type OblivionActorMovement with
    --- Carried weight divided by capacity. Above 1 the actor is overburdened.
    read LoadRatio: number?
    read IsSwimming: boolean
    read IsRunning: boolean
    read IsSneaking: boolean
    read IsBlocking: boolean
    read Stance: string?
    --- Observe one live field on this component.
    function GetPropertyChangedSignal(self, property: string): Signal<>
end
