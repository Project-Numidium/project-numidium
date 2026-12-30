export type ControlActions = {
    Use: boolean,
    Blocking: boolean?,
    UsePressed: boolean?,
    AttackType: string?,
    Stance: ("Nothing" | "Weapon" | "Spell")?,
    Window: ("Inventory" | "QuickKeys" | "Close")?,
}
