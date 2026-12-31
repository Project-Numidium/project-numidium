declare extern type TES4PackageRecord extends Record with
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
    read TES4Conditions: {{Entry: number, Flags: number, FunctionId: number, Comparison: number, Parameter1: number, Parameter2: number, FormId: string?}}?
end
