export type ActivationResult = {
    TargetId: string,
    Reason: ("Unavailable" | "Busy" | "Stale" | "Controls" | "Interaction" | "Permission" | "Reach" | "Rules" | "Travel" | "InvalidAction" | "Locked" | "Progression")?,
    Result: "Applied" | "Handled" | "Rejected",
}
