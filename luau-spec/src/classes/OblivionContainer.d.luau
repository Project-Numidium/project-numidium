declare extern type OblivionContainer extends Container with
    read ReferenceId: string?
    read IsDisabled: boolean
    read OwnerId: string?
    read IsScripted: boolean
end
