declare extern type Inventory extends Object with
    read TotalWeight: number
    read Capacity: number
    read IsResolved: boolean
    read ItemAdded: Signal<Item>
    read ItemRemoved: Signal<Item>
    function GetItems(self): { Item }
end
