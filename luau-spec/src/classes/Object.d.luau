declare extern type Object with
    --- Opaque within this world. After removal only identity, IsValid and IsA remain accessible.
    read Id: string
    read Revision: number
    read ClassName: string
    read IsValid: boolean
    read Name: string
    read Parent: Object?
    --- Fires with the name of a changed property or attribute. ViewerData indicates private replica fields.
    read Changed: Signal<string>
    --- Includes game specializations. After checking IsA("OblivionActor"), use object :: OblivionActor.
    function IsA(self, className: string): boolean
    function GetChildren(self): { Object }
    function GetPropertyChangedSignal(self, name: string): Signal<>
    function GetAttributeChangedSignal(self, name: string): Signal<>
    function GetAttribute(self, name: string): AttributeValue?
    --- SERVER only. Attributes last for this object lifetime. Pass nil to clear one.
    --- @param replicate Use true for normal replication or specify a narrower ReplicationScope. Defaults to server only.
    function SetAttribute(self, name: string, value: AttributeValue?, replicate: (boolean | ReplicationScope)?): ()
end
