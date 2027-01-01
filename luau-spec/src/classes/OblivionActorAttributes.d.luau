declare extern type OblivionActorAttributes with
    read Strength: number?
    read Intelligence: number?
    read Willpower: number?
    read Agility: number?
    read Speed: number?
    read Endurance: number?
    read Personality: number?
    read Luck: number?
    read Aggression: number?
    read Level: number?
    read Race: string?
    read Sex: string?
    read ClassId: string?
    --- Observe one live field on this component.
    function GetPropertyChangedSignal(self, property: string): Signal<>
end
