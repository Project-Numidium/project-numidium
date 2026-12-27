--- Local playback for one visible actor. Discard the handle when the actor leaves the scene.
declare extern type Animator with
    read Actor: Actor
    read IsValid: boolean
    read IsLocal: boolean
    read FirstPerson: boolean
    read IsBipedal: boolean
    --- Ground contact including steep slopes, using prediction for the local actor.
    read Grounded: boolean
    read Swimming: boolean
    read Running: boolean
    read Sneaking: boolean
    read Stance: string
    read EquipmentGroup: string
    --- Whether the animation group for the selected weapon or spell requires both hands.
    read EquipmentTwoHanded: boolean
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
    --- Show the equipped ammunition on a drawn ranged weapon without firing or consuming it.
    ShowAmmunition: boolean
    read AmmunitionPosition: Vector3?
    read WeaponPosition: Vector3?
    --- Rendered actor origin, including local prediction or interpolation.
    read Position: Vector3
    --- Override the visibility of the offhand attachment. Assign nil to restore automatic visibility.
    ShowOffhand: boolean?
    --- Supply a cosmetic gaze target or nil to resume automatic tracking.
    function LookAt(self, target: Actor?): ()
    function HasAnimation(self, name: string): boolean
    --- Play once, or supply a non-empty key to loop once per bone. Returns false for an empty model or missing bone.
    function PlayEffect(self, model: string, bone: string?, texture: string?, loopKey: string?): boolean
    --- Stop all attachments with this loop key on the actor.
    function StopEffect(self, loopKey: string): ()
    --- Drive equipped model controllers from this group. Use an empty name to clear it.
    function SetEquipmentAnimation(self, name: string, relativeTime: boolean): ()
    function SetAimPose(self, pitchWeight: number, precise: boolean): ()
    function LoadAnimation(self, name: string): AnimationTrack
end
