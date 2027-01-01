declare extern type OblivionDoor extends Door with
    read ReferenceId: string?
    read IsDestroyed: boolean
    read IsDisabled: boolean
    read OwnerId: string?
    read IsScripted: boolean
    read KeyId: string?
    read DestinationYaw: number?
    read DestinationX: number?
    read DestinationY: number?
    read DestinationZ: number?
end
