declare extern type SceneNode with
    Name: string
    read Kind: "Group" | "Model" | "Player"
    --- The root has no parent. Other nodes may move within the same viewport.
    Parent: SceneNode?
    Position: Vector3
    Rotation: Quaternion
    --- Local position and orientation relative to Parent. Leaves Scale unchanged.
    Transform: Transform
    Scale: Vector3
    Visible: boolean
    function AddGroup(self, name: string?): SceneNode
    function AddModel(self, path: string): SceneNode
    --- Adds one independent player preview per viewport in an active world.
    function AddLocalPlayer(self): SceneNode
    function FindFirstChildByName(self, name: string): SceneNode?
    function GetChildren(self): { SceneNode }
    --- Removes this node and its descendants. The root is released by Viewport:Destroy().
    function Destroy(self): ()
end
