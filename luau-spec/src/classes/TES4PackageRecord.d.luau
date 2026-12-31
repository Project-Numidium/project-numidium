declare extern type TES4PackageRecord extends Record with
    read Month: number?
    read Weekday: number?
    read Date: number?
    read Hour: number?
    read Duration: number?
    read PackageType: number
    read PackageFlags: number
    read LocationType: number?
    read LocationRadius: number?
    read LocationId: string?
    read LocationForm: number?
    read TargetType: number?
    read TargetRadius: number?
    read TargetId: string?
    read TargetForm: number?
    read TES4Conditions: {TES4Condition}?
end
