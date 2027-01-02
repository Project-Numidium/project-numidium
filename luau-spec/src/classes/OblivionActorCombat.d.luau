declare extern type OblivionActorCombat with
    read IsInCombat: boolean
    --- SERVER. The actual opponent, even when several players share the same player FormID.
    read Target: OblivionActor?
    --- Advances for every accepted swing, including misses.
    read AttackSequence: number?
    read TargetFormId: number?
    read IgnoresFriendlyHits: boolean
    --- Observe one live field on this component.
    function GetPropertyChangedSignal(self, property: string): Signal<>
    --- SERVER. Start combat against a live target in the same cell.
    --- An idle, conscious NPC or creature responds immediately without waiting for a hit.
    function Start(self, target: OblivionActor): ()
    --- SERVER. Clear the target and request package evaluation.
    function Stop(self): ()
end
