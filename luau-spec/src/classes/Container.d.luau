declare extern type Container extends WorldObject with
    read Record: ContainerRecord?
    read Inventory: Inventory?
end
