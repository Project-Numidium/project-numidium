--- Local and hosted worlds share the same SERVER rules. CLIENT requests return a sequence number.
--- The local actor reports LastCombatRequest and CombatAccepted when the SERVER processes an intent.
export type CombatService = {
    --- CLIENT only. Returns the current character's known spell IDs.
    GetSpells: ((self: CombatService) -> {string})?,
    --- CLIENT. Begin a held attack, then release or cancel. SERVER resolves aim and impact from the actor.
    RequestBeginAttack: ((self: CombatService, attackType: string?) -> number)?,
    RequestReleaseAttack: ((self: CombatService) -> number)?,
    RequestCancelAttack: ((self: CombatService) -> number)?,
    --- Most recent local attack input for prediction. Compare its sequence to LastCombatRequest.
    GetPendingAttack: ((self: CombatService) -> (number?, string?, string?))?,
    RequestAttack: ((self: CombatService) -> number)?,
    RequestCast: ((self: CombatService, spell: string) -> number)?,
    RequestEnchantment: ((self: CombatService, item: Item) -> number)?,
    --- SERVER only. Adds a castable spell to a player actor's spellbook. Returns false if already known.
    LearnSpell: ((self: CombatService, actor: Actor, spell: SpellRecord) -> boolean)?,
    --- SERVER only. Removes a learned spell and returns whether the spellbook changed.
    ForgetSpell: ((self: CombatService, actor: Actor, spell: SpellRecord) -> boolean)?,
    --- CLIENT selected cast source. Pass nil to clear, or an item instead of a spell.
    SelectMagic: ((self: CombatService, spell: string?, item: Item?) -> ())?,
    --- CLIENT. Fires when the selected source changes or is cleared.
    SelectedMagicChanged: Signal<>?,
    --- Returns the selected source ID and whether it refers to an inventory item.
    GetSelectedMagic: ((self: CombatService) -> (string?, boolean?))?,
    --- SERVER only. An optional target steers aim. Collision determines what is actually hit.
    --- A true result means the action began. It can still miss or be resisted.
    BeginAttack: ((self: CombatService, actor: Actor, attackType: string?) -> boolean)?,
    ReleaseAttack: ((self: CombatService, actor: Actor, target: Actor?) -> boolean)?,
    CancelAttack: ((self: CombatService, actor: Actor) -> boolean)?,
    Attack: ((self: CombatService, actor: Actor, target: Actor?) -> boolean)?,
    --- SERVER. Apply resolved health damage, returning the amount lost. Continuous sources
    --- such as spells and hazards do not interrupt a current damage flash.
    ApplyDamage: ((self: CombatService, actor: Actor, amount: number, attacker: Actor?, continuous: boolean?) -> number)?,
    Cast: ((self: CombatService, actor: Actor, target: WorldObject?, spell: string) -> boolean)?,
    UseEnchantment: ((self: CombatService, actor: Actor, target: WorldObject?, item: Item) -> boolean)?,
    SetDifficulty: ((self: CombatService, value: number) -> ())?,
    UseSkill: ((self: CombatService, actor: Actor, skill: string, scale: number?) -> boolean)?,
    ServeJail: ((self: CombatService, actor: Actor, days: number) -> boolean)?,
}
