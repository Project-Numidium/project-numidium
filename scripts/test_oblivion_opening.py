'''Exercise the prison opening through production Luau UI and authenticated client requests.'''

import argparse
import os
import re
from pathlib import Path
import shutil
import subprocess
import tempfile

from test_oblivion_scene import prepare

STARTUP = '''
local Services = Numidium.Services
local Run = Services.RunService
local Game = require('scripts.numidium-v2.game')
Run.EngineReady:Connect(function()
    Game.Initialize()
    local title = Game.StartTitle()
    local saves = Services.SaveService
    local world = saves:GetWorlds()[1]
    -- Walk into the distance condition authored in ValenDrethScript.
    local walk = 0
    Services.PlayerControlService.InputStep:Connect(function(state)
        if world or not state.Enabled or Services.UIService:IsInputCaptured() then
            return
        end
        walk += state.DeltaTime
        -- After the taunts, walk back across the authored sensor and wait
        -- there for the guards. This is the application's input scope.
        if walk > 60 and walk <= 62.1 then
            Services.PlayerControlService:RequestMovement({
                Forward = 1, Right = 0, Run = false, Sneak = false, Jump = false,
                Yaw = math.pi / 2, Pitch = 0,
            })
        elseif walk <= 0.22 then
            Services.PlayerControlService:RequestMovement({
                Forward = 1, Right = 0, Run = false, Sneak = false, Jump = false,
                Yaw = -math.pi / 2, Pitch = 0,
            })
        end
    end)
    local started = false
    local elapsed, playing = 0, nil
    Run.WorldEntered:Connect(function() playing = 0 end)
    Run.PreRender:Connect(function(dt)
        elapsed += dt
        if elapsed > 240 then
            Services.MenuService.Quit()
        elseif playing then
            playing += dt
            if world and playing > 3 then
                Services.MenuService.Quit()
            elseif not world and playing > 196 then
                playing = nil
                local request = assert(saves:SaveSnapshot('Audience', 'Manual'))
                request.Completed:Connect(function(status)
                    print('OPENING_SAVE', status)
                    Services.MenuService.Quit()
                end)
            end
        elseif title.Intro.Playing then
            title.Intro:Advance()
        elseif title.Root.Visible and title.Overlay.Visible and not started then
            started = true
            if world then
                local character = saves:GetWorldCharacters(world.Id)[1]
                assert(character.PlayerName == 'Aelia')
                local snapshot = saves:GetSnapshots(world.Id, character.Id)[1]
                assert(saves:PlayWorld(world.Id, character.Id, snapshot.Id))
            else
                title.SkipIntro = true
                title:PrepareGame('Prison')
            end
        end
    end)
end)
'''

# Exercise the installed condition evaluator with all 20 race and sex combinations.
TAUNTS = '''
local function CheckTaunts()
    local skill = Services.RecordService:GetByEditorId('SKIL', 'SkillSpeechcraft')
    assert(skill and skill:IsA('TES4SkillRecord') and skill.SkillName == 'Speechcraft')
    assert(skill.SkillIndex == 32 and #skill.MasterMessage > 0)
    local nord = Services.RecordService:GetByEditorId('RACE', 'Nord')
    assert(nord.ArmorerBonus == 5)
    local Appearance = require('scripts.numidium-v2.oblivion.appearance')
    local ObjectFields = (function()
        -- INSERT_FIELDS
    end)()
    local InventoryScripts = (function()
        -- INSERT_INVENTORY
    end)()
    local Queries = (function()
        -- INSERT_QUERIES
    end)()
    local Matches = (function()
        -- INSERT_CONDITIONS
    end)()
    local topic = Services.RecordService:GetRecord('oblivion.esm:0x32adf')
    local speaker = {Record = Services.RecordService:GetRecord('oblivion.esm:0x25200')}
    local quest = {Id = 'oblivion.esm:0x2466e', Slots = {tauntcount = 6}}
    local test = {Matches = Matches, Quests = {}, Warn = function(_, message) error(message) end}
    test.Quests[quest.Id] = quest
    local count
    function test:Read(ref, slot)
        assert(ref == quest and slot == quest.Slots.tauntcount)
        return count
    end
    local branches = {
        Argonian = {0x33339}, Breton = {0x33352, 0x33353}, ['Dark Elf'] = {0x33357, 0x3335b},
        ['High Elf'] = {0x33365, 0x33366}, Imperial = {0x3334e}, Khajiit = {0x3333d},
        Nord = {0x33341, 0x33345}, Orc = {0x3336a, 0x3336b}, Redguard = {0x33349, 0x3334a},
        ['Wood Elf'] = {0x3335f, 0x33360},
    }
    for race, starts in branches do
        for index, sex in {'Male', 'Female'} do
            test.Player = {Attributes = {
                Race = function() return Appearance.RaceId(race) end,
                Sex = function() return index - 1 end,
            }}
            test.Actors = {Resolve = function(_, ref)
                assert(ref.Object == test.Player)
                return test.Player
            end}
            local taunts = {}
            for i = 1, 4 do
                count = i - 1
                for _, id in topic.InfoIds do
                    if test:Matches(Services.RecordService:GetRecord(id), speaker) then
                        taunts[i] = tonumber(id:match(':0x(%x+)$'), 16)
                        break
                    end
                end
            end
            assert(taunts[1] == (starts[index] or starts[1]) and taunts[2] and taunts[3] and taunts[4] == 0x4f235,
                'Incorrect taunts for ' .. race .. ' ' .. sex .. ' ' .. tostring(taunts[1]))
        end
    end
    print('DRETH_BRANCHES', 20)

    -- A topic's availability, its quest conditions, and the winning INFO can change independently.
    local Dialogue = (function()
        -- INSERT_DIALOGUE
    end)()
    local function Stage(value)
        return {{Entry = 0, Flags = 96, FunctionId = 58, FormId = quest.Id, Comparison = value}}
    end
    local data = {
        topic = {InfoIds = {'later', 'first'}, TES4Conditions = Stage(1)},
        owner = {TES4Conditions = Stage(2)},
        later = {RecordId = 'later', QuestId = 'owner', TES4Conditions = Stage(3)},
        first = {RecordId = 'first', QuestId = 'owner'},
    }
    test.Records = {GetRecord = function(_, key) return data[key] end}
    test.Pages = {Get = function(_, scope, player, page, key)
        assert(scope == 'CharacterWorld' and player == test.Player and page == 'OBHeard')
        return key == 'first'
    end}
    test.Response = Dialogue.Response
    local links = {ChoiceTopicIds = {'topic'}}
    quest.Stage = 0
    assert(#Dialogue.Choices(test, links, speaker) == 0)
    quest.Stage = 1
    assert(#Dialogue.Choices(test, links, speaker) == 0)
    quest.Stage = 2
    assert(Dialogue.Choices(test, links, speaker)[1].Heard)
    quest.Stage = 3
    local changed = Dialogue.Choices(test, links, speaker)[1]
    assert(changed.Info.RecordId == 'later' and not changed.Heard)
    local greeting = Services.RecordService:GetByEditorId('DIAL', 'GREETING')
    assert(table.find(greeting.QuestIds, quest.Id))
    local Packages = (function()
        -- INSERT_AI
    end)()
    local date = {Month = 1, Day = 1, DaysPassed = 2, Hour = 1}
    local calendar = {GetAttribute = function(_, key) return date[key] end}
    local schedule = {Month = 11, Date = 31, Hour = 22, Duration = 4}
    assert(Packages.Scheduled(calendar, schedule))
    date.Hour = 2
    assert(not Packages.Scheduled(calendar, schedule))
    local records = Services.RecordService
    assert(records:GetRecord('oblivion.esm:0x2c81c').PackageType == 6)
    assert(#records:GetAll('IDLE') > 0)
    local legacy = records:GetRecord('oblivion.esm:0x2930d')
    assert(legacy.TES4Conditions[2].FunctionId == 67 and legacy.TES4Conditions[2].Form == 164010)
    assert(#records:GetRecord('oblivion.esm:0x293b6').TES4Conditions == 3)
    local found = false
    for _, record in records:GetAll('QUST') do
        for _, row in record.TES4Conditions or {} do
            if row.Target > 0 then
                assert(row.Entry == 0 and record.Targets[row.Target].Id)
                found = true
            elseif row.Entry > 0 then
                assert(record.StageEntries[row.Entry].Entry == row.Entry)
            end
        end
    end
    assert(found)
    local warnings = 0
    test.Warn = function() warnings += 1 end
    local rows = {
        {Entry = 0, Flags = 1, FunctionId = 999, Comparison = 0},
        {Entry = 0, Flags = 4, FunctionId = 58, GlobalId = 'minimum', FormId = quest.Id},
        {Entry = 0, Target = 1, Flags = 0, FunctionId = 58, FormId = quest.Id, Comparison = 1},
    }
    data.minimum = {Value = 3}
    test.Pages = {Get = function() return nil end}
    assert(test:Matches({TES4Conditions = rows}, speaker) and warnings == 1)
    assert(not test:Matches({TES4Conditions = rows}, speaker, 0, 1))
    rows[1].Flags = 0
    assert(not test:Matches({TES4Conditions = rows}, speaker))
    local origin = {SpaceId = 'world:a', CellId = 'cell:a', Position = Numidium.Vector3.new(0, 0, 0)}
    local target = {SpaceId = 'world:a', CellId = 'cell:b', Position = Numidium.Vector3.new(3, 4, 12)}
    local spatial = {Snapshot = function(_, ref) return ref end}
    assert(Queries[1].Run(spatial, origin, target) == 13)
    assert(Queries[32].Run(spatial, origin, target) == false)
    target.SpaceId = 'world:b'
    assert(Queries[1].Run(spatial, origin, target) > 1000000)
    assert(Queries[1].Run(spatial, origin, nil) == nil)
    local member = {Record = {Factions = {{Id = 'a', Rank = 1}, {Id = 'b', Rank = 3}}}}
    local Factions = (function()
        -- INSERT_FACTIONS
    end)()
    member.Factions = Factions.new(member)
    test.Actors.Resolve = function(_, ref) return ref end
    assert(Queries[73].Run(test, member, {Id = 'b'}) == 3)
    assert(not Queries[71].Run(test, member, {Id = 'c'}))
    local PickIdle = (function()
        -- INSERT_IDLES
    end)()
    local tree = {
        {RecordId = 'b', ParentId = 'root', PreviousId = 'z', Motion = 'characters/_male/b.kf'},
        {RecordId = 'z', ParentId = 'root', Motion = 'characters/_male/z.kf'},
        {RecordId = 'root', Motion = 'characters/_male/idleanims'},
    }
    local attrs = {}
    local object = {
        Record = {Model = 'Characters/_Male/Skeleton.nif'},
        AI = attrs,
        GetAttribute = function(_, name) return attrs[name] end,
        SetAttribute = function(_, name, value) attrs[name] = value end,
    }
    test.Records.GetAll = function() return tree end
    PickIdle(test, {Object = object})
    assert(attrs.IdleMotion == 'characters/_male/z.kf' and attrs.IdleRequest == 1)
    tree[3].TES4Conditions = rows
    PickIdle(test, {Object = object})
    assert(attrs.IdleMotion == nil)
    local Lifecycle = (function()
        -- INSERT_LIFECYCLE
    end)()
    local Quests = (function()
        -- INSERT_QUESTS
    end)()
    local storage, notices, fragments = {}, {}, {}
    local actor = {SetAttribute = function() end}
    local owner = {Actor = actor}
    local sample = {
        RecordId = 'sample', EditorId = 'sample', QuestFlags = 1, Priority = 5,
        IsA = function(_, name) return name == 'TES4QuestRecord' end,
        StageEntries = {
            {Stage = 10, Entry = 1, Flags = 0, Text = 'First'},
            {Stage = 10, Entry = 2, Flags = 0, Text = 'Excluded'},
            {Stage = 20, Entry = 3, Flags = 1, Text = 'Last'},
        },
        TES4Conditions = {{Entry = 2, Flags = 0, FunctionId = 309, Comparison = 1}},
    }
    local function Session()
        local vm = setmetatable({
            Player = actor, Quests = {}, Matches = Matches, Clock = calendar, Actors = {},
            Players = {GetPlayers = function() return {owner} end},
            Records = {
                GetAll = function() return table.freeze({sample}) end,
                GetRecord = function() return sample end,
            },
            Pages = {
                Get = function(_, _, _, page, key) return storage[page .. key] end,
                Set = function(_, _, _, page, key, value) storage[page .. key] = value end,
            },
            Attach = function(_, ref, record) ref.Record = record return ref end,
            Dispatch = function(_, _, _, _, _, _, index) table.insert(fragments, index) end,
            Event = {Result = -1},
            QuestChanged = {FireClient = function(_, player, _, _, status)
                assert(player == owner)
                table.insert(notices, status)
            end},
        }, {__index = Quests})
        for key, method in Lifecycle do
            vm[key] = method
        end
        vm:StartWorld()
        return vm
    end
    -- Server-side activation belongs to a placement, never to a player or a scan.
    do
        local calls, restored = 0, false
        local cell = {Id = 'cell:sample'}
        local placement = {
            Id = '42', Parent = cell, Record = {ScriptId = 'test'}, IsValid = true,
            IsA = function() return false end,
            IsDisabled = true,
        }
        function cell:GetChildren() return {placement} end
        local function NewWorld()
            local world = Session()
            world.Event.OnLoad = 21
            world.Instances, world.References = {}, {}
            function world:Bind(form, object)
                if not self.References[form] then
                    local instance = {Form = form, Id = 'sample:42', Object = object, Code = {{Event = 21}}}
                    self.References[form] = instance
                    table.insert(self.Instances, instance)
                end
                return self.References[form]
            end
            world.Navigation = {SetLinkedPathPointsEnabled = function(_, object, enabled)
                assert(object == placement and enabled == false)
                restored = true
            end}
            function world:Dispatch(ref, event)
                assert(self.Player == actor and event == 21 and ref.Loaded)
                if calls > 0 then assert(restored) end
                restored = false
                self.Pages:Set('World', nil, 'OBLinkedPoints', ref.Id, false)
                calls += 1
            end
            return world
        end
        local function Scan(world)
            world:ScanCells({cell})
            world:LoadReference(world.Instances[1], actor)
        end
        local world = NewWorld()
        Scan(world)
        assert(calls == 0)
        placement.IsDisabled = false
        Scan(world)
        Scan(world)
        assert(calls == 1)
        world:ScanCells({})
        assert(#world.Instances == 0)
        Scan(world)
        assert(calls == 2)
        Scan(NewWorld())
        assert(calls == 3)
    end
    local vm = Session()
    local started = vm.Quests.sample
    assert(started and started.Running)
    vm:SetStage(started, 10)
    vm:SetStage(started, 10)
    assert(#fragments == 1 and fragments[1] == 1 and notices[1] == 'added')
    vm:SetStage(started, 20)
    assert(started.Completed and notices[2] == 'completed' and fragments[2] == 3)
    assert(#storage.Questssample.History == 2 and storage.Questssample.History[2].Text == 'Last')
    vm:SetRunning(started, false)
    vm = Session()
    assert(not vm:IsRunning(sample) and not vm.Quests.sample)
    local restored = vm:Quest('sample')
    assert(restored.Stage == 20 and restored.Done['10'] and restored.Completed and restored.Suspended)
    vm:SetRunning(restored, true)
    assert(vm:IsRunning(sample) and not restored.Suspended)
    print('QUEST_LIFECYCLE_PASSED')
    print('DIALOGUE_CONDITIONS_PASSED')
end
'''

# Observe the actual HUD instance only in the isolated test resources.
CHECK = '''
local Run = Services.RunService
local elapsed = 0
local nextAction = 0
local sample = 0
local previous
local step = 0
local lastPosition
local walked = 0
local heard = {}
local nextLine, lastLine = 0, nil
local baurusStart, captainStart
local overlap = false
local lastVoice
local frozen, response, voiceTime, serial
local fadingOut, hidden, fadingIn, fadeVerified = false, false, false, false
Run.PreRender:Connect(function(dt)
    elapsed += dt
    local actor = Services.PlayerService.LocalPlayer.Actor
    local clock = Services.WorldService:GetObjectById('simulation')
    local stage = clock and clock:GetAttribute('Charactergen') or 5
    if stage >= 14 then
        local opacity = hud.Root.Opacity
        assert(hud.Reticle.Opacity == 0.5)
        if actor:GetAttribute('PlayerControlsDisabled') then
            if opacity > 0 and opacity < 1 then
                fadingOut = true
            elseif opacity == 0 then
                assert(not hud.Root.Visible)
                hidden = true
            end
        elseif hidden and opacity > 0 and opacity < 1 then
            fadingIn = true
        elseif fadingIn and opacity == 1 and hud.Root.Visible then
            if not fadeVerified then
                assert(fadingOut)
                print('CONTROL_FADE_PASSED')
                fadeVerified = true
            end
        end
    end
    local emperor = Services.WorldService:GetObjectById(tostring(0x32a18))
    if emperor then
        if lastPosition then
            local distance = (emperor.Position - lastPosition).Magnitude
            if distance < 24 then
                walked += distance
            end
        end
        lastPosition = emperor.Position
    end
    if previous ~= stage then
        print('OPENING_STAGE', stage, elapsed, walked, emperor and emperor.Position, actor.Position)
        print('SCENE_GATE', stage)
        previous = stage
    end
    local channels = hud.Interaction.Speech.Channels
    if channels[0x1fc43] and channels[0x32a15] then
        overlap = true
    end
    if stage == 10 then
        local baurus = Services.WorldService:GetObjectById(tostring(0x32a17))
        local captain = Services.WorldService:GetObjectById(tostring(0x32a15))
        baurusStart = baurusStart or baurus.Position
        captainStart = captainStart or captain.Position
        -- CGBaurusToMarker9 takes him partway down the stairs, above the cell.
        assert(baurus.Position.Z > 175, 'Baurus skipped the stair landing')
    elseif stage == 12 and captainStart then
        local captain = Services.WorldService:GetObjectById(tostring(0x32a15))
        local baurus = Services.WorldService:GetObjectById(tostring(0x32a17))
        assert((baurus.Position - baurusStart).Magnitude > 400, 'Baurus never went to the landing')
        assert((captain.Position - captainStart).Magnitude > 500, 'Captain never descended')
        captainStart = nil
    end
    local current = hud.Interaction.Speaking
    if current and current ~= lastLine and current.Path:find('chargenmain') and nextLine < 14 then
        lastLine = current
        -- Renault's arrival starts the cell exchange even if the last
        -- question or reply on the stairs hasn't started yet.
        if (nextLine == 6 or nextLine == 7) and current.Path:find('00032b0b_1.mp3', 1, true) then
            nextLine = 8
        end
        print('STAIR_LINE', nextLine, current.Speaker, current.Path, current.Audio, elapsed)
        assert(current.Path:find(string.format('%08x_1.mp3', 0x32b03 + nextLine), 1, true))
        if nextLine == 4 then
            assert(current.Expression == 'Sad' and current.Strength == 0.8)
        end
        nextLine += 1
    end
    if current and current ~= lastVoice and string.find(current.Path, 'chargentaunt2') then
        lastVoice = current
        local expected = ({'0003334e','0003334f','00033350','0004f235'})[#heard + 1]
        assert(expected and string.find(current.Path, expected .. '_1.mp3', 1, true))
        print('DRETH_LINE', current.Path, elapsed)
        table.insert(heard, elapsed)
    end
    if elapsed < nextAction then
        return
    end
    nextAction = elapsed + 0.6
    local opening = hud.Interaction
    local menu = opening.Menu
    local creation = opening.Creation
    if step == 0 and stage == 20 and elapsed > 1 then
        assert(not creation and not Services.UIService:IsInputCaptured())
        assert(actor:GetAttribute('CharacterName') == 'Aelia' and not actor:GetAttribute('DialogueSpeaker'))
        assert(Services.WorldService:GetObjectById(tostring(0x1fc41)).IsOpen and emperor.Position.Y > 2000)
        assert(actor:GetAttribute('Speechcraft') == 15 and actor:GetAttribute('HeavyArmor') == 15)
        local axes = actor:GetAttribute('FaceAxes')
        -- The nose bridge and beard tone changes must both survive SQLite restoration.
        assert(axes and string.byte(axes, 40) == 90 and string.byte(axes, 53) == 82)
        assert(actor:GetAttribute('Age') == 32 and actor:GetAttribute('Shade') == 1)
        assert(actor:GetAttribute('HairId') ~= '' and actor:GetAttribute('EyesId') ~= '')
        assert(actor:GetAttribute('HairColor') == 0xc9a775 and actor:GetAttribute('Length') == 7)
        print('OPENING_RESTORED')
        step = 7
    elseif step == 0 and stage == 5 then
        assert(creation and creation.Capture and creation.Root.Visible and Services.UIService:IsInputCaptured())
        assert(not menu.Root.Visible and opening.Caption.Text == '')
        assert(actor:GetAttribute('PlayerControlsDisabled') and actor:GetAttribute('PlayerLookingDisabled'))
        local light = {Color = Numidium.Vector3.new(1, 1, -1), Offset = Numidium.Vector3.new(0, 0, 0), Radius = 50}
        assert(not pcall(function() Services.CameraService:SetActorPreview({}, 0, 0, 0, 0, light) end))
        CheckTaunts()
        local date = Services.TimeService:GetTime()
        assert(date.Day == 27 and date.Month == 8 and date.Year == 433 and math.floor(date.Hour) == 1)
        creation:BeginOrbit({DeviceId = 1, LocalX = 0})
        creation:MoveOrbit({DeviceId = 1, LocalX = creation:Pixels(210)})
        assert(math.abs(creation.Orbit - math.pi / 2) < 0.05)
        creation:OnInput('Escape')
        creation:OnInput('b')
        assert(creation.Capture and creation.Root.Visible)
        opening.Request:FireServer('Create', 'Rejected', 'Imperial', 'Female', '1,1,2,5,999,0,0,0,0,0')
        opening.Request:FireServer('Create', 'Rejected', 'Imperial', 'Male', '1,1,2,5,30,0,0,0,0,0~bad')
        print('SHEET', 'Main')
        step = 1
    elseif step == 1 then
        assert(stage == 5 and not actor:GetAttribute('CharacterName') and creation.Capture)
        assert(creation.Entry.Text == '' and creation.Race == 'Imperial' and creation.Sex == 'Male')
        creation.Footer:FireActivated()
        assert(creation.Pending == 'Name')
        creation.Alert.Confirm:FireActivated()
        creation.Entry.Text = 'Test'
        creation.Rows[1].Button:FireActivated()
        assert(creation.Page == 'Race' and #creation.Description.Text > 0)
        assert(creation.Entry.Visible and creation.NameField.Background.Root.Enabled)
        step = 'FocusName'
    elseif step == 'FocusName' then
        creation.NameField.Background:FireActivated()
        step = 'EditName'
    elseif step == 'EditName' then
        assert(Services.UIService:GetFocusedWidget() == creation.Entry)
        creation.NameField:SetText('Aelia')
        assert(not creation.NameField.Background.Label.Visible)
        local race = creation.Rows[2].Selector
        race:OnInput('Left')
        assert(creation.Race == 'High Elf')
        race:OnInput('dpright')
        assert(creation.Race == 'Imperial')
        print('SHEET', 'Race')
        step = 2
    elseif step == 2 then
        if sample < 20 then
            if sample == 10 then
                creation.Rows[1].Selector:Step(1)
            end
            creation.Rows[2].Selector:Step(1)
            print('PREVIEW', sample)
            sample += 1
            nextAction = elapsed + 0.32
            return
        end
        assert(creation.Race == 'Imperial' and creation.Sex == 'Female')
        creation.Footer:FireActivated()
        creation.Rows[3].Button:FireActivated()
        creation.Rows[1].Selector:Step(1)
        creation.Rows[2].Selector:Step(1)
        creation.Rows[3].Slider:SetValue(0)
        assert(creation.Values.Color == 3 and creation.Values.Length == 0)
        step = 2.5
    elseif step == 2.5 then
        creation.Rows[2].Selector:Step(1)
        creation.Rows[3].Slider:SetValue(7)
        assert(creation.Values.Color == 4 and creation.Values.Length == 7)
        step = 2.75
    elseif step == 2.75 then
        creation.Footer:FireActivated()
        creation.Rows[2].Button:FireActivated()
        print('SHEET', 'Face')
        step = 3
    elseif step == 3 then
        creation.Rows[3].Button:FireActivated()
        print('SHEET', 'Random')
        step = 3.1
    elseif step == 3.1 then
        creation.Alert.Cancel:FireActivated()
        assert(creation.Values[1] == nil)
        creation.Rows[3].Button:FireActivated()
        creation.Alert.Confirm:FireActivated()
        assert(creation.Values[1] ~= nil)
        creation.Rows[4].Button:FireActivated()
        creation.Alert.Confirm:FireActivated()
        assert(creation.Values[1] == 0)
        creation.Rows[2].Button:FireActivated()
        creation.Rows[1].Button:FireActivated()
        creation.Rows[1].Slider:SetValue(4)
        creation.Footer:FireActivated()
        creation.Footer:FireActivated()
        creation.Rows[1].Button:FireActivated()
        print('SHEET', 'Shape')
        step = 3.2
    elseif step == 3.2 then
        -- Focus requests are applied at the next UI layout pass.
        creation.Focus[6]:Focus()
        step = 3.25
    elseif step == 3.25 then
        assert(Services.UIService:GetFocusedWidget() == creation.Focus[6])
        creation:OnInput('dpdown')
        assert(creation.Offset == 1)
        creation.Scroll:OnPointerDown({LocalY = creation.Scroll.Length, DeviceId = 1})
        assert(creation.Offset == 2)
        creation.Scroll:SetValue(3)
        assert(creation.Rows[6].Item.Text == 'Nose')
        print('SHEET', 'ShapeEnd')
        step = 3.3
    elseif step == 3.3 then
        creation.Rows[6].Button:FireActivated()
        assert(creation.Rows[1].Label.Text == 'Nose bridge shallow/deep')
        local slider = creation.Rows[1].Slider
        slider:OnPointerDown({LocalX = slider.Center, DeviceId = 1})
        slider:OnPointerMove({LocalX = slider.Length, DeviceId = 1})
        assert(slider.Value == slider.Maximum)
        slider:EndDrag({LocalX = slider.Inset + 0.65 * slider.Travel, DeviceId = 1})
        assert(slider.Value == 12)
        slider:OnInput('Left')
        slider:OnInput('dpright')
        assert(slider.Value == 12)
        print('SHEET', 'Nose')
        step = 4
    elseif step == 4 then
        creation.Scroll:SetValue(7)
        creation.Footer:FireActivated()
        assert(creation.Offset == 3)
        creation.Footer:FireActivated()
        creation.Footer:FireActivated()
        creation.Rows[5].Slider:SetValue(32)
        creation.Rows[6].Slider:SetValue(1)
        print('SHEET', 'Updated')
        step = 4.5
    elseif step == 4.5 then
        creation.Footer:FireActivated()
        creation.Alert.Cancel:FireActivated()
        assert(creation.Capture and creation.Entry.Text == 'Aelia')
        creation.Footer:FireActivated()
        creation.Alert.Confirm:FireActivated()
        assert(creation.Capture and Services.UIService:IsInputCaptured())
        step = 5
    elseif step == 5 and actor:GetAttribute('CharacterName') and opening.Notice.Capture then
        local notice = opening.Notice
        assert(not creation.Capture and notice.Capture and Services.UIService:IsInputCaptured())
        assert(notice.Title.Text == 'Quest added' and notice.Name.Text == 'Tutorial')
        assert(notice.Date.Text == '27th of Last Seed, 3E433')
        assert(notice.Pause and string.find(notice.Body.Text, 'To move forward'))
        assert(not string.find(notice.Body.Text, '&sUActn') and string.find(notice.Body.Text, 'push W'))
        notice:Enqueue('MQ01', 10, 'updated', 28, 8, 433)
        notice:Enqueue('MQ01', 10, 'completed', 29, 8, 433)
        sample = clock:GetAttribute('Seconds')
        step = 5.1
    elseif step == 5.1 then
        assert(clock:GetAttribute('Seconds') == sample)
        opening.Notice.Continue:FireActivated()
        assert(not Services.UIService:IsInputCaptured())
        assert(not actor:GetAttribute('PlayerControlsDisabled') and not actor:GetAttribute('PlayerLookingDisabled'))
        step = 5.2
    elseif step == 5.2 or step == 5.3 then
        local notice = opening.Notice
        assert(notice.Capture and notice.Pause)
        assert(notice.Title.Text == (if step == 5.2 then 'Quest updated' else 'Quest completed'))
        notice.Continue:FireActivated()
        step = if step == 5.2 then 5.3 else 5.5
    elseif step == 5.5 and stage == 17 and menu.Root.Visible then
        assert(#heard == 4 and nextLine == 14 and overlap, 'Missing independent speech')
        print('STAIR_DIALOGUE_COMPLETE')
        assert(actor:GetAttribute('Race') == 'Imperial' and actor:GetAttribute('Sex') == 'Female')
        assert(actor:GetAttribute('CharacterName') == 'Aelia')
        assert(opening.Talking == 0x32a18 and actor:GetAttribute('DialogueSpeaker') == opening.Talking)
        assert((actor.Position - emperor.Position).Magnitude < 110, 'Emperor failed to approach before greeting')
        step = 6
    elseif step == 6 and menu.Root.Visible then
        assert(menu.Pause and menu.Capture and not hud.Root.Visible)
        assert(menu.Name.Text == emperor.Name and menu.Scroll.Thumb.Visible == (menu.Scroll.Maximum > 0))
        local time = Services.TimeService:GetTime().SimulationSeconds
        if frozen then
            assert(frozen == time, 'Dialogue advanced private simulation time')
        end
        frozen = time
        if response ~= opening.Answer then
            response = opening.Answer
            voiceTime = nil
            print('SCENE_MARKER', response)
        elseif not menu.Waiting then
            local channel = channels[0x32a18]
            if channel and channel.Current then
                assert(menu.Skip.Root.Visible and menu.Description.Text == Services.FontService:WrapText(
                    channel.Current.Text, menu.CaptionWidth, {Font = 'Oblivion.Shadowed', TextSize = menu.Description.TextSize}))
                assert(not menu.Viewport.Visible and not menu.Scroll.Root.Visible and not menu.ExitButton.Root.Visible)
                if not voiceTime then
                    voiceTime, serial = channel.Current.Time, channel.Current.Serial
                    return
                end
                assert(channel.Current.Serial ~= serial or channel.Current.Time > voiceTime, 'Speaker froze with the world')
                voiceTime, serial = channel.Current.Time, channel.Current.Serial
                menu.Skip:FireActivated()
                assert(channel.Current.Skipped)
                return
            end
            assert(menu.Viewport.Visible and not menu.Description.Visible and not menu.Skip.Root.Visible)
            if #menu.Items == 0 then
                menu.ExitButton:FireActivated()
            else
                local topic = menu.Buttons[1]
                local color = topic.Label.TextColor
                topic.Hovered = true
                topic:OnPointerDown({ButtonName = 'Left', DeviceId = 1})
                assert(topic.Highlight.Visible and topic.Label.TextColor == color)
                topic:OnPointerUp({ButtonName = 'Left', DeviceId = 1})
                topic.Hovered = false
                topic:UpdateState()
            end
        end
    elseif stage == 20 and step == 6 and emperor.Position.Y > 2000 then
        local wall = Services.WorldService:GetObjectById(tostring(0x1fc41))
        assert(not menu.Capture and not menu.Pause and not menu.Root.Visible)
        assert(wall.IsOpen and not wall.IsMoving)
        assert(emperor.Position.Y > 2000 and walked > 5000)
        assert(fadeVerified and hud.Root.Opacity == 1 and hud.Root.Visible,
            'Missing scripted HUD transition')
        print('OPENING_COMPLETE', walked)
        step = 7
    end
end)
'''


def check_speech(text, log):
    lines = [int(i) for i in re.findall(r"STAIR_LINE\t(\d+)\t", text)]
    if lines not in [list(range(end)) + list(range(8, 14)) for end in (6, 7, 8)]:
        raise SystemExit(f"Unexpected staircase sequence {lines}. See {log}")
    arrival = text.find("OPENING_STAGE\t12\t")
    last_stairs = lines[lines.index(8) - 1]
    if not text.index(f"STAIR_LINE\t{last_stairs}\t") < arrival < text.index("STAIR_LINE\t8\t"):
        raise SystemExit(f"Cell dialogue did not follow the captain's arrival. See {log}")
    if 'STAIR_DIALOGUE_COMPLETE' not in text or ('  Renderer: OpenAL' in text
            and len(re.findall(r"STAIR_LINE[^\n]+\ttrue\t", text)) != len(lines)):
        raise SystemExit(f"Missing staircase dialogue. See {log}")
    tracks = re.findall(r"Actor speech .*chargenmain_(\w+)_1.lip frames=([1-9]\d*) meshes=([1-9]\d*) gaze=(\d)", text)
    ids = [key for key, _, _, _ in tracks]
    if ids[:len(lines)] != [f"{0x32b03 + i:08x}" for i in lines]:
        raise SystemExit(f"Missing facial tracks {ids}. See {log}")
    if text.count("Actor speech sound/voice/oblivion.esm/redguard/m/charactergen_chargenvoice_00032b13_1.lip") != 1:
        raise SystemExit(f"Missing or repeated passage dialogue. See {log}")
    if any(gaze != '1' for _, _, _, gaze in tracks[1:len(lines)-1]) or 'expression=Sad strength=0.8' not in text:
        raise SystemExit(f"Missing conversation target or emotion. See {log}")


def check_taunt_timing(text):
    # In a sound-enabled stock installation each Imperial recording must finish
    # before the next one starts. Allow a small margin for frame sampling.
    if '  Renderer: OpenAL' not in text:
        return
    starts = [float(value) for value in re.findall(r"DRETH_LINE\t[^\t]+\t([0-9.]+)", text)]
    if len(starts) != 4 or any(b - a < duration - 0.25 for a, b, duration in
                               zip(starts, starts[1:], (14.00, 10.97, 10.21))):
        raise SystemExit(f"Unexpected Imperial taunt timing {starts}")


def run(binary, data, renderer="vulkan"):
    root = Path(__file__).resolve().parents[1]
    profile = Path(tempfile.mkdtemp(prefix="opening-", dir=root / "ai-tests"))
    print(profile, flush=True)
    prepare(binary, data, profile, renderer=renderer)
    scripts = profile / "resources/vfs/scripts/numidium-v2"
    (scripts / "startup.v2.lua").write_text(STARTUP, encoding="utf-8")
    (scripts / "world_ui.v2.lua").write_bytes(
        (binary.parent / "resources/vfs/scripts/numidium-v2/world_ui.v2.lua").read_bytes())
    # Only this test profile replicates the monitored quest stage to the client.
    simulation = scripts / "oblivion/simulation.lua"
    source = simulation.read_text(encoding="utf-8")
    tick = "    Advance(delta)"
    assert source.count(tick) == 1
    simulation.write_text(source.replace(tick, tick + """
    local stage = Pages:Get('World', nil, 'OBStages', 'oblivion.esm:0x2466e')
    if stage and stage ~= clock:GetAttribute('Charactergen') then
        clock:SetAttribute('Charactergen', stage, true)
    end"""), encoding="utf-8")
    conditions = scripts / "oblivion/obscript/conditions.lua"
    queries = conditions.with_name("queries.lua").read_text(encoding="utf-8")
    check = TAUNTS.replace("-- INSERT_QUERIES", queries).replace("-- INSERT_CONDITIONS", conditions.read_text(encoding="utf-8")) + CHECK
    for module in ("lifecycle", "quests", "inventory", "idles", "dialogue"):
        check = check.replace(f"-- INSERT_{module.upper()}", conditions.with_name(f"{module}.lua").read_text(encoding="utf-8"))
    for module in ("ai", "fields", "factions"):
        source = (scripts / f"oblivion/actors/{module}.lua").read_text(encoding="utf-8")
        check = check.replace(f"-- INSERT_{module.upper()}", source)
    hud = scripts / "oblivion/startup.lua"
    # The scene test's HUD assertions assume its own locked-gate approach and camera sweep.
    original = binary.parent / "resources/vfs/scripts/numidium-v2/oblivion/startup.lua"
    source = original.read_text(encoding="utf-8").replace("if Loading.SkipMenu then", "if true then")
    hud.write_text(source.replace("    hud:Mount()", "    hud:Mount()\n" + check),
                   encoding="utf-8")
    # Trusted simulation modules are resolved relative to the executable.
    root = profile / "bin"
    root.mkdir()
    for filename in (binary.name, "numidium.cfg", "defaults.bin", "gamecontrollerdb.txt"):
        shutil.copy2(binary.parent / filename, root / filename)
    shutil.copytree(profile / "resources", root / "resources")
    env = {**os.environ, "NUMIDIUM_DEBUG_LEVEL": "VERBOSE", "NUMIDIUM_MORPH_PROFILE": "1"}
    env["PATH"] = str(binary.parent) + os.pathsep + env["PATH"]
    binary = root / binary.name
    for name, markers in [('client', ('PREVIEW\t19', 'DRETH_BRANCHES\t20', 'DIALOGUE_CONDITIONS_PASSED', 'QUEST_LIFECYCLE_PASSED', 'OPENING_COMPLETE', 'OPENING_SAVE\tSaved')),
                          ('restore', ('OPENING_RESTORED',))]:
        log = profile / f"{name}.log"
        with log.open("w", encoding="utf-8") as output:
            result = subprocess.run([binary, "--replace=config", "--config", profile],
                                    cwd=profile, env=env,
                                    stdout=output, stderr=subprocess.STDOUT, timeout=270)
        text = log.read_text(encoding="utf-8", errors="replace")
        if re.search(r"(?:unresolved (?:condition|query)|invalid arguments for) GetDistance\b", text):
            raise SystemExit(f"Unresolved prison distance check. See {log}")
        if name == "client":
            check_taunt_timing(text)
            check_speech(text, log)
        if name == "client" and len(re.findall(r"Actor outfit actor:\d+ ", text)) < 20:
            raise SystemExit(f"Missing character previews. See {log}")
        if renderer == "vulkan":
            if name == "client":
                markers += ("Strand material textures/characters/hair/grey.dds lookup=1 height=1 layer=1",)
            markers += ("VSG client scene: live interior", "VSG placement 130113 bound 2 shapes to 2 rigid poses",
                        "VSG placement 130116 bound 4 shapes to 2 rigid poses",
                        "VSG actor parts:")
            if "VSG legacy depth" in text or not re.search(r"VSG actor parts: [1-9]\d* skins, [1-9]\d* rigid", text):
                raise SystemExit(f"Missing native actor skins or attachments. See {log}")
        if result.returncode or any(marker not in text for marker in markers) or " E] " in text:
            raise SystemExit(f"Opening failed ({result.returncode}). See {log}")
    print("Opening passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--numidium", type=Path, required=True)
    parser.add_argument("--data", type=Path, required=True)
    parser.add_argument("--renderer", choices=("opengl", "vulkan"), default="vulkan")
    args = parser.parse_args()
    run(args.numidium.resolve(), args.data.resolve(), args.renderer)
