declare extern type OblivionActorAI with
    read IsGuard: boolean
    --- SERVER. Package currently selected by the actor's AI.
    read CurrentPackage: TES4PackageRecord?
    --- SERVER. The active package record ID.
    read CurrentPackageId: string?
    read IsUnconscious: boolean
    read IsAlerted: boolean
    read LookTargetFormId: number?
    read IdleMotion: string?
    read IdleRequest: number?
    --- Observe one live field on this component.
    function GetPropertyChangedSignal(self, property: string): Signal<>
    --- SERVER. Invalidate the selected package for the next simulation step.
    function EvaluatePackage(self): ()
end
