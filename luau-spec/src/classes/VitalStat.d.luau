declare extern type VitalStat with
    --- SERVER may assign current values. Hidden or unavailable values return nil.
    Current: number?
    --- SERVER may override the maximum for this actor.
    Maximum: number?
    read Changed: Signal<>
end
