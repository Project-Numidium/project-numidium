export type ControlActions = {
    Use: boolean,
    UsePressed: boolean?,
    AttackType: string?,
    Stance: ("Nothing" | "Weapon" | "Spell")?,
    Window: ("Inventory" | "QuickKeys" | "Journal" | "Close")?,
}
