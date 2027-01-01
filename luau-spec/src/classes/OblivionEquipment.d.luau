--- Visible equipped stacks by Oblivion slot. GetRecord supplies public appearance without inventory access.
declare extern type OblivionEquipment extends Equipment with
    read Head: OblivionItem?
    read Hair: OblivionItem?
    read UpperBody: OblivionItem?
    read LowerBody: OblivionItem?
    read Hands: OblivionItem?
    read Feet: OblivionItem?
    read RightRing: OblivionItem?
    read LeftRing: OblivionItem?
    read Amulet: OblivionItem?
    read CarriedRight: OblivionItem?
    read BackWeapon: OblivionItem?
    read SideWeapon: OblivionItem?
    read Quiver: OblivionItem?
    read CarriedLeft: OblivionItem?
    read Torch: OblivionItem?
    read Tail: OblivionItem?
end
