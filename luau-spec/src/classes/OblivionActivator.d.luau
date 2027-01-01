declare extern type OblivionActivator extends Activator with
    read ReferenceId: string?
    read IsDestroyed: boolean
    read IsDisabled: boolean
    read OwnerId: string?
    read IsScripted: boolean
    read DefaultAction: string?
end
