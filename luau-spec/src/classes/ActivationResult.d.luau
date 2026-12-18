export type ActivationResult = {
    TargetId: string,
    Reason: ("Unavailable" | "Busy" | "Stale" | "Controls" | "Interaction" | "Permission" | "Reach" | "Rules" | "Travel" | "InvalidAction")?,
    Result: "Applied" | "Handled" | "Rejected",
}
