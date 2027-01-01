declare extern type OblivionItem extends Item with
    read ReferenceId: string?
    read IsDisabled: boolean
    read OwnerId: string?
    read IsScripted: boolean
    read IsEquipLocked: boolean
end
