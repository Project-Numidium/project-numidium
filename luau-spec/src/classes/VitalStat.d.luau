declare extern type VitalStat with
    --- SERVER may assign current values. Hidden or unavailable values return nil.
    Current: number?
    read Maximum: number?
    read Changed: Signal<>
end
