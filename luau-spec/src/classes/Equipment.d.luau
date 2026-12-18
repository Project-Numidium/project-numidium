declare extern type Equipment extends Object with
    --- Returns the live stack when its inventory is visible.
    function GetItem(self, slot: string): Item?
    --- Public equipped appearance.
    function GetRecord(self, slot: string): ItemRecord?
end
