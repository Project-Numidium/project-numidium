-- Exercise real replica userdata as well as the deterministic UI below.
local test = Numidium.Services.FocusTest
local player = Numidium.Services.PlayerService.LocalPlayer
assert(player.Actor.Morrowind.FactionRanks.guild == 2)
assert(player.Actor.Morrowind.Expelled.outcast)

test.FocusChanged:Connect(function(target)
    if target then
        assert(target == Numidium.Services.WorldService:GetObjectById('door'))
        assert(target.Locked and target.LockLevel == 100 and target.Faction == 'guild')
        assert(target.Morrowind.OwnerRank == 2 and target.Morrowind.OwnerGlobalValue == 1)
        assert(not target:GetBoundingBox())

        target.Changed:Connect(function(name)
            assert(name == 'Locked' and not target.Locked)
            test.Changed()
        end)
    end

    test.Changed()
end)

local fixture = require('tooltip_services')
fixture.UI.Morrowind.Constants = require('scripts.numidium-v2.morrowind.ui.constants')
fixture.UI.Morrowind.Tooltip = require('scripts.numidium-v2.morrowind.ui.components.tooltip')
fixture.UI.Morrowind.Label = require('scripts.numidium-v2.morrowind.ui.components.label')
-- A plain label must carry its own color even when the shared renderer uses a white skin.
assert(fixture.UI.Morrowind.Label.new().TextColor == '#dfc99f')
assert(fixture.UI.Morrowind.Constants.TextColor == '#caa560')

local services = fixture.Services
local records = fixture.Morrowind.Records
local enum = fixture.Morrowind.Enum
local Item = require('scripts.numidium-v2.morrowind.ui.tooltips.item')
local Magic = require('scripts.numidium-v2.morrowind.ui.tooltips.magic')
local SpellEffect = require('scripts.numidium-v2.morrowind.ui.spell_effect')
local WorldTooltip = require('scripts.numidium-v2.morrowind.ui.tooltips.world')

local dagger = {
    Name = 'Iron Dagger', Count = 1, Weight = 3, Condition = 400, Soul = '', Revision = 1,
    IsA = function(_, kind) return kind == 'Item' end,
    Record = {
        ClassName = 'WeaponRecord', Type = enum.WeaponType.ShortBladeOneHand, Value = 1, Icon = 'dagger.dds',
        Chop = {4, 5}, Slash = {4, 5}, Thrust = {5, 5}, Reach = 1, Speed = 2.5, Health = 400,
    },
}

local details = Item.Describe(dagger)
assert(not details.Icon and details.Title == 'Iron Dagger')
assert(table.concat(details.Lines, '|') == 'Type: Short Blade, One Handed|Chop: 4 - 5|Slash: 4 - 5|Thrust: 5 - 5|Condition: 400/400|Range: 6 ft|Speed: 250%|Weight: 3|Value: 1')
assert(Item.Describe(dagger, nil, true).Icon == 'dagger.dds')

local ItemProperties = require('scripts.numidium-v2.morrowind.item_properties')
local Rules = require('scripts.numidium-v2.morrowind.magic_rules')

for _, kind in {'LockpickRecord', 'ProbeRecord'} do
    local tool = {Condition = 7, Record = {ClassName = kind, Uses = 25}}
    local current, maximum = ItemProperties.GetCondition(tool)
    assert(current == 7 and maximum == 25)
    tool.Condition = -1
    assert(ItemProperties.GetCondition(tool) == 25)
end

assert(not Rules.PowerAvailable(35, {DaysPassed = 2, Hour = 10.99}))
assert(Rules.PowerAvailable(35, {DaysPassed = 2, Hour = 11}))

local arrow = table.clone(dagger)
arrow.Record = table.clone(dagger.Record)
arrow.Record.Type = enum.WeaponType.Arrow

assert(Item.Describe(arrow).Lines[1] == 'Weight: 3')
services.SettingsService.Gameplay.ShowProjectileDamage = true
assert(Item.Describe(arrow).Lines[2] == 'Attack: 4 - 5')
arrow.Record.Type = enum.WeaponType.MarksmanThrown
assert(Item.Describe(arrow).Lines[2] == 'Attack: 8 - 10')
assert(ItemProperties.GetCondition(arrow) == nil)

local armor = {
    Name = 'Iron Boots', Count = 1, Weight = 10, Condition = 35, Soul = '',
    Record = {ClassName = 'ArmorRecord', Type = enum.ArmorType.Boots, Armor = 10, Health = 40, Value = 12},
}
records.GameSettings.iBaseArmorSkill = {Value = 30}

local worn = Item.Describe(armor, {HeavyArmor = {Modified = 60}})
assert(worn.Lines[1] == 'Armor Rating: 20' and worn.Lines[2] == 'Condition: 35/40')

records.MagicEffects.Heal = {
    NameSetting = 'sEffectRestoreHealth', Icon = 'heal.dds', MagnitudeUnit = 'Points',
    SchoolId = 'restoration', Flags = 0, BaseCost = 5,
}

local effects = {{EffectId = 'Heal', Min = 1, Max = 5, Duration = 1, Range = enum.EffectRange.Self, Area = 0}}
local ring = {
    Name = 'Healing Ring', Count = 1, Weight = 0.1, Charge = 12, Soul = '',
    Record = {
        ClassName = 'ClothingRecord', Value = 30,
        Enchantment = {Type = enum.EnchantmentType.WhenUsed, Charge = 20, Flags = 0, Effects = effects},
    },
}

local enchanted = Item.Describe(ring)
assert(enchanted.Lines[3] == 'Cast When Used' and enchanted.MaxCharge == 20 and enchanted.Charge == 12)
assert(enchanted.Effects[1].Icon == 'heal.dds')
assert(SpellEffect.Describe(enchanted.Effects[1]) == 'Heal 1 to 5 pts for 1 secs on Self')
ring.Charge = -1
assert(Item.Describe(ring).Charge == 20)
local auto = table.clone(ring.Record.Enchantment)
auto.Flags = 1
records.GameSettings.iMagicItemChargeUse = {Value = 6}
records.GameSettings.fEffectCostMult = {Value = 1}
local full, capacity = Rules.ItemCharge(records, auto, -1)
assert(full == 12 and capacity == 12 and Rules.ItemCharge(records, auto, 3) == 3)

ring.Record.Enchantment.Type = enum.EnchantmentType.ConstantEffect
assert(not Item.Describe(ring).Charge)

local spell = {Name = 'Heal', Flags = 0, Type = enum.SpellType.Spell, Effects = effects}
assert(Magic.DescribeSpell(spell).Lines[1] == 'School: Restoration')
spell.Cost = 10
assert(#Magic.DescribeSpell(spell).Lines == 1)
assert(Magic.DescribeSpell(spell, nil, true).Lines[2] == 'Cast Cost: 10')
local calculated = table.clone(spell)
calculated.Flags = 1
assert(Magic.DescribeSpell(calculated, nil, true).Lines[2] == 'Cast Cost: 2')
local caster = {
    Morrowind = {Stats = {
        Skills = {Restoration = {Modified = 30}},
        Attributes = {Willpower = {Modified = 40}, Luck = {Modified = 40}},
        Fatigue = {Current = 100, Maximum = 100},
        Magicka = {Current = 10},
    }},
    GetAttribute = function(self, key) return self[key] end,
}

local function Chance()
    local _, chance = Rules.CastChance(records, caster, spell)
    return chance
end

assert(Chance() == 77.5)
caster.Sound = 2
assert(Chance() == 75)
caster.Morrowind.Stats.Fatigue.Current = -5
assert(Chance() == 45)
caster.Silence = 1
assert(Chance() == 0)
caster.Silence = 0
caster.Morrowind.Stats.Magicka.Current = 9
assert(Chance() == 0)
caster.GodMode = true
assert(Chance() == 100)

spell.Type = enum.SpellType.Power
assert(#Magic.DescribeSpell(spell).Lines == 0)
local potion = {ClassName = 'PotionRecord', Effects = effects, Value = 10}
local description = {Effects = {}}
Magic.AddAlchemy(description, potion, {Alchemy = {Modified = 0}})
assert(description.Effects[1].Unknown)
Magic.AddAlchemy(description, potion, {Alchemy = {Modified = 100}})
assert(SpellEffect.Describe(description.Effects[2]) == 'Heal 1 to 5 pts for 1 secs')
records.Spells.heal = {Name = 'Heal', Flags = 0, Type = enum.SpellType.Spell, Effects = effects}

local preview = {Id = 'heal', Type = 'Spell', Name = 'Heal', Effects = enchanted.Effects}
assert(Magic.DescribeSpell(preview).Lines[1] == 'School: Restoration')

local Ownership = require('scripts.numidium-v2.morrowind.ownership')
local Debug = require('scripts.numidium-v2.morrowind.ui.tooltips.debug')
local ownership = Ownership.new()
local actor = {Morrowind = {FactionRanks = {guild = 1}, Expelled = {}}}
local controls = services.PlayerControlService
local gameplay = services.SettingsService.Gameplay
local ui = services.UIService

local function Prepare(target)
    target.IsValid = true
    target.Changed = fixture.Watch(target, 'Changed')
    target.GetAttribute = function(self, name) return self[name] end
    target.GetBoundingBox = function(self)
        return {X = 1, Y = 1}, {X = 3, Y = 3, Z = self.Top}
    end

    return target
end

Prepare(dagger)
dagger.Top = 0.4
dagger.Owner = 'someone'
dagger.Faction = ''
dagger.Morrowind = {StolenFrom = {['Owner:merchant'] = 2}}
controls.Focus = dagger

local world = WorldTooltip.new()
world:Mount()
world:Update()
local body = world.View.Body
assert(world.Tooltip.Background.ColorTint == '#260000' and ui.Highlight)
dagger.Top = 0.5
dagger.Changed.Handler('Position')
world:Update()
assert(world.View.Body == body and world.Tooltip.Root.Position.Y == 180)
gameplay.HighlightOwnedItems = false
gameplay.Signals.HighlightOwnedItems.Handler()
world:Update()
assert(world.View.Body == body and not body.Destroyed and world.Tooltip.Background.ColorTint == '#000000' and ui.Highlight)
gameplay.HighlightOwnedItems = true
dagger.Owner = 'Player'
dagger.Changed.Handler('Owner')
world:Update()
assert(world.Tooltip.Background.ColorTint == '#000000' and not ui.Highlight)
ui.Debug = true
world:Update()
local debugInfo = Item.Describe(dagger)
Debug.Append(debugInfo, dagger)
assert(table.find(debugInfo.Lines, 'Stolen 2 from merchant'))

local Description = require('scripts.numidium-v2.morrowind.ui.tooltips.description')
local destination = Description.new('Door')
records.Cells.exterior = {Name = '', RegionId = 'coast'}
records.Regions.coast = {Name = 'Bitter Coast'}
destination:Location({Teleport = true, DestinationCellId = 'exterior', LockLevel = 0})
assert(destination.Lines[2] == 'Bitter Coast')

local CellNames = require('scripts.numidium-v2.morrowind.cell_names')
local exteriorId = 'Esm3ExteriorCell:1:1'
assert(CellNames.GetDisplayName(exteriorId, records, 'Wilderness') == 'Wilderness')
records.Cells[exteriorId] = {Name = '', RegionId = 'coast'}
assert(CellNames.GetDisplayName('cell:' .. exteriorId, records, 'Wilderness') == 'Bitter Coast')
records.Cells[exteriorId].Name = 'Seyda Neen'
assert(CellNames.GetDisplayName(exteriorId, records, 'Wilderness') == 'Seyda Neen')
assert(CellNames.GetDisplayName('cell:New Interior', records, 'Wilderness') == 'New Interior')

local door = Prepare({
    Name = 'Door', Locked = true, LockLevel = 100, Top = 0.3, Owner = 'guard', Morrowind = {StolenFrom = {}},
    IsA = function(_, kind) return kind == 'Door' end,
})
controls.FocusChanged.Handler(door)
world:Update()
local locked = world.View.Body
assert(ui.Highlight and not dagger.Changed.Handler)
door.Locked = false
door.Changed.Handler('Locked')
world:Update()
assert(world.View.Body == locked and not locked.Destroyed and not ui.Highlight)
assert(world.View.Labels[1].Text == 'Unlocked' and world.View.Labels[2].Text == 'Owner: guard')
assert(not world.View.Labels[3].Visible)
door.Trapped = true
door.Changed.Handler('Trapped')
world:Update()
assert(ui.Highlight)
ui.Captured = true
world:Update()
assert(not world.Tooltip.Root.Visible and not ui.Highlight)
ui.Captured = false
world:Update()
assert(world.Tooltip.Root.Visible and world.Tooltip.Root.Position.Y == 60)
controls.FocusChanged.Handler(nil)
world:Update()
assert(not world.Tooltip.Root.Visible and not ui.Highlight)
world.View:Render(enchanted)
local charge = world.View.Bar
local effect = world.View.EffectRows[1]

assert(charge.Caption.Text == '12/20' and effect.Icon.Source == 'heal.dds')
world.View:RenderSpell(spell)
assert(not world.View.ChargeRow.Visible and not world.View.Lines.Visible and world.View.EffectRows[1] == effect)
world.View:RenderMessage('Message')
assert(not world.View.Effects.Visible and not world.View.Icon.Visible)
world.View:Render(enchanted)
assert(world.View.ChargeRow.Visible and world.View.Bar == charge and world.View.EffectRows[1] == effect)

dagger.Owner = ''
dagger.Faction = 'Guild'
dagger.Morrowind.OwnerRank = 2
assert(ownership:WouldSteal(actor, dagger))
actor.Morrowind.FactionRanks.guild = 2
assert(ownership:CanUse(actor, dagger))
actor.Morrowind.Expelled.guild = true
assert(ownership:WouldSteal(actor, dagger))
dagger.Morrowind.OwnerGlobal = 'released'
dagger.Morrowind.OwnerGlobalValue = 1
assert(ownership:CanUse(actor, dagger))
local chest = {
    IsA = function(_, kind) return kind == 'Container' end,
    Record = {RecordId = 'stolen_goods'},
}
assert(ownership:WouldSteal(actor, dagger, chest))
assert(ownership:GetOwner(actor, dagger, nil, {Owner = 'Guard'}) == 'Owner:guard')

local Feedback = require('scripts.numidium-v2.morrowind.ui.inventory.feedback')
local feedback = Feedback.new()
assert(feedback.Layer.Overlay and feedback.Layer.Parent == fixture.UI.Root)
assert(feedback.Tooltip.Root.Parent == feedback.Layer)
ui.Debug = false
Prepare(chest)
dagger.Parent = {Parent = chest, IsA = function(_, kind) return kind == 'Inventory' end}
feedback:ShowItem(dagger)
feedback.Tooltip:Update(0.9)
assert(not feedback.View.Body and not feedback.Tooltip.Root.Visible)
assert(not feedback.Layer.Raised)
feedback:ShowItem(nil)
feedback.Tooltip:Update(1)
assert(not feedback.View.Body)
feedback:ShowItem(dagger)
feedback.Tooltip:Update(0.5)
dagger.Changed.Handler('Condition')
feedback:Update(0.1)
feedback:ShowItem(dagger)
assert(not feedback.View.Body)
feedback.Tooltip:Update(0.5)
assert(feedback.Tooltip.Root.Visible and feedback.Tooltip.Background.ColorTint == '#260000')
assert(feedback.Layer.Raised)
chest.Record.RecordId = 'public_chest'
chest.Changed.Handler('Record')
feedback:Update(0.1)
assert(feedback.Tooltip.Background.ColorTint == '#000000')
feedback:ShowItem(nil)
assert(not chest.Changed.Handler and not dagger.Changed.Handler)

dagger.Parent = {IsA = function(_, kind) return kind == 'Cell' end}
dagger.Morrowind.OwnerGlobalValue = 0
feedback:ShowItem(dagger)
feedback.Tooltip:Update(1)
assert(feedback.InWorld and feedback.Tooltip.Background.ColorTint == '#260000')
dagger.Morrowind.OwnerGlobalValue = 1
dagger.Changed.Handler('ViewerData')
feedback:Update(0.1)
assert(feedback.Tooltip.Background.ColorTint == '#000000')

feedback.Layer.Raised = false
feedback:Drag('test.dds')
assert(not feedback.InWorld and not dagger.Changed.Handler)
assert(feedback.Layer.Raised and feedback.Icon.Visible)
feedback:Drag(nil)
assert(not feedback.Icon.Visible)
feedback.Layer.Raised = false
feedback:ShowError()
assert(feedback.Layer.Raised and feedback.Tooltip.Root.Visible)
feedback:Update(2)
assert(not feedback.Tooltip.Root.Visible)
