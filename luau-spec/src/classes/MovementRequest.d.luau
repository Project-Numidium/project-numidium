--- One input step. Both axes are in [-1, 1]. The server determines actor and position.
export type MovementRequest = {
    --- Actor orientation in radians. Positive yaw turns right from +Y.
    Yaw: number?,
    Pitch: number?,
    Forward: number,
    Right: number,
    Jump: boolean,
    Run: boolean,
    Sneak: boolean,
    Stance: ("Nothing" | "Weapon" | "Spell")?,
    Blocking: boolean?,
    ThirdPerson: boolean?,
}
