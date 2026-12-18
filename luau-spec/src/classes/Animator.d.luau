--- Local playback for one visible actor. Discard the handle when the actor leaves the scene.
declare extern type Animator with
    read Actor: Actor
    read IsValid: boolean
    read IsLocal: boolean
    read FirstPerson: boolean
    read Grounded: boolean
    read Swimming: boolean
    read Running: boolean
    read Sneaking: boolean
    read Stance: string
    read EquipmentGroup: string
    read EquipmentSuffix: string
    read BaseAnimation: string
    read UpperAnimation: string
    read Speed: number
    read Forward: number
    read Right: number
    read TurnSpeed: number
    read SimulationTime: number
    read HeadYaw: number
    read HeadPitch: number
    read LookTarget: Actor?
    AutoLook: boolean
    ShowEquipment: boolean
    --- Supply a cosmetic gaze target or nil to resume automatic tracking.
    function LookAt(self, target: Actor?): ()
    function HasAnimation(self, name: string): boolean
    function LoadAnimation(self, name: string): AnimationTrack
end
