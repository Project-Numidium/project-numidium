declare extern type OblivionActorDialogue with
    read SpeakerFormId: number?
    read InfoId: string?
    read Choices: string?
    read Heard: string?
    read Revision: number?
    --- Observe one live field on this component.
    function GetPropertyChangedSignal(self, property: string): Signal<>
end
