declare extern type OblivionActorLife with
    --- Current health. On SERVER use Damage, Kill and Resurrect for life transitions.
    read Health: number?
    read MaxHealth: number?
    read Magicka: number?
    read MaxMagicka: number?
    read Fatigue: number?
    read MaxFatigue: number?
    read IsDead: boolean
    read IsEssential: boolean
    read IsKnockedDown: boolean
    read IsGhost: boolean
    read RecoverAt: number?
    --- Observe one live field on this component.
    function GetPropertyChangedSignal(self, property: string): Signal<>
    --- SERVER. Applies finite nonnegative damage with essential recovery and death handling.
    function Damage(self, amount: number): ()
    --- SERVER. An essential actor is knocked down instead.
    function Kill(self, killer: OblivionActor?): boolean
    --- SERVER. Restores a dead actor without decrementing past death counts.
    function Resurrect(self): boolean
end
