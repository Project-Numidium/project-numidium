declare extern type Equipment extends Object with
    --- Returns the live stack when its inventory is visible.
    function GetItem(self, slot: string): Item?
    --- Public equipped appearance.
    function GetRecord(self, slot: string): ItemRecord?
    --- Equipped records by slot, without reading the actor's inventory.
    function GetRecords(self): { [string]: ItemRecord }
end
