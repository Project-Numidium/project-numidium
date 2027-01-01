import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';

const spec = JSON.parse(readFileSync(new URL('../dist/numidium-v2.json', import.meta.url), 'utf8'));
const types = new Map(spec.declarations.map(entry => [entry.name, entry]));

function member(type, group, name) {
    const entry = types.get(type)[group].find(item => item.name === name);
    assert.ok(entry, 'Missing ' + type + '.' + name);
    return entry;
}

test('world services separate shared capabilities and game-specific APIs', () => {
    member('MorrowindServices', 'properties', 'ActorService');
    member('MorrowindServices', 'properties', 'CharacterService');
    member('OblivionServices', 'properties', 'OBScriptService');
    member('MorrowindActorService', 'methods', 'SetPackage');
    for (const [service, method] of [['ItemService', 'GetProperty'], ['EquipmentService', 'Equip'], ['ReferenceService', 'Resolve'], ['NavigationService', 'HasLinkedPoints'],
        ['ContactService', 'GetActorsInTrigger'], ['ActorMovementService', 'MoveRelative'],
        ['AnimationService', 'GetAnimationKeys'], ['PersistenceService', 'RequestAutosave']]) {
        member('Services', 'properties', service);
        member(service, ['AnimationService', 'PersistenceService'].includes(service) ? 'properties' : 'methods', method);
    }
});

test('world lighting exposes a complete client profile', () => {
    assert.ok(member('Services', 'properties', 'LightingService'));
    assert.ok(member('LightingService', 'methods', 'SetProfile'));
    assert.ok(member('LightingService', 'methods', 'SetEnvironment'));
    assert.ok(member('LightingService', 'methods', 'SetLightOverrides'));
    for (const field of ['Model', 'RecordId', 'Type', 'Direction', 'Offset', 'InnerAngle', 'OuterAngle',
        'Intensity', 'AmbientSpill', 'CastShadows'])
        assert.ok(member('LightOverride', 'properties', field));
    assert.ok(member('LightingService', 'methods', 'SetLightVolumes'));
    for (const field of ['Start', 'Finish', 'Radius', 'Density', 'Color'])
        assert.ok(member('LightVolume', 'properties', field));
    assert.ok(member('LightingService', 'methods', 'SetFoliagePatterns'));
    for (const field of ['SurfaceMoisture', 'Twilight', 'TwilightWarmth', 'NightDarkness', 'Moonlight',
        'LocalScattering', 'GroundMist', 'RiverMist', 'UnderwaterShafts',
        'MistHeight', 'MistTurbulence', 'MistDispersion', 'MistSpeed', 'MistCoverage',
        'LocalLightBoost', 'EmissiveBoost', 'BloomThreshold'])
        assert.ok(member('LightingEnvironment', 'properties', field));
    for (const field of ['SunriseHour', 'SunsetHour', 'SunriseDuration', 'SunsetDuration'])
        assert.ok(member('WeatherRecord', 'properties', field));
    assert.ok(member('LightingService', 'methods', 'GetResolvedProfile'));
    for (const field of ['Exposure', 'AmbientOcclusion', 'ContactShadows', 'ShadowSoftness', 'SunScattering', 'SkyLight',
        'Filmic', 'Contrast', 'Saturation', 'Temperature', 'ShadowLift', 'BounceLight', 'SpecularResponse', 'AerialPerspective', 'HeightFog', 'EmissiveBoost', 'Bloom', 'BloomThreshold', 'BloomRadius',
        'OcclusionRadius', 'OcclusionSlices', 'ContactLength', 'ReflectionDetail', 'WaterAbsorption', 'WaveStrength', 'ReflectionBlur', 'EdgeSmoothing', 'Sharpness',
        'NightDarkness', 'Moonlight', 'Twilight', 'TwilightWarmth', 'LocalLightBoost', 'ShaftContrast',
        'CloudRim', 'AdaptationLimit', 'SplitTone',
        'InteriorReach', 'InteriorFill', 'InteriorFloor', 'WorldBounce', 'BounceScattering', 'BounceQuality',
        'LightRadiusScale', 'QuadraticAttenuation', 'FlickerMovement',
        'Spotlights', 'SpotShadowCount', 'LocalScattering', 'VolumeShadows', 'Anisotropy', 'InteriorScattering', 'GroundMist',
        'RiverMist', 'MoonShafts', 'UnderwaterShafts', 'LightVolumes',
        'MistHeight', 'MistTurbulence', 'MistDispersion', 'MistSpeed', 'MistCoverage',
        'Underwater', 'TemporalAA', 'Penumbra', 'EnvironmentBlend',
        'SunGlare', 'LensFlare', 'EyeAdaptation', 'AirScattering', 'VolumetricFog', 'SunShafts', 'CloudShadows',
        'CloudLighting', 'CloudCoverage', 'CloudDensity', 'CloudAltitude', 'VolumeQuality', 'CloudQuality',
        'Wetness', 'Puddles', 'MaterialResponse', 'Parallax', 'LeafTransmission', 'WindResponse',
        'FoliageLight', 'Reflections', 'ReflectionProbe', 'IndirectLight', 'Irradiance', 'TraceQuality'])
        assert.ok(member('LightingProfile', 'properties', field));
});

test('every declaration has a unique name and points to its original fragment', () => {
    assert.equal(spec.schemaVersion, 1);
    assert.equal(types.size, spec.declarations.length);
    for (const { name, source } of spec.declarations) {
        const file = new URL('../' + source.file, import.meta.url);
        const lines = readFileSync(file, 'utf8').split('\n');
        assert.ok(lines[source.line - 1].includes(name), name);
    }
    assert.equal(types.get('Numidium').kind, 'Global');
    assert.equal(types.get('Alignment').kind, 'Enum');
    assert.deepEqual(types.get('Alignment').items, ['Start', 'Center', 'End', 'Stretch']);
    assert.equal(types.get('Frame').extends, 'Widget');
    assert.equal(types.get('CursorService').kind, 'Service');
    assert.equal(types.get('Cursor').kind, 'DataType');
});

test('classes and services use explicit directories regardless of declaration syntax', () => {
    for (const entry of spec.declarations) {
        const file = entry.source.file;
        if (file.startsWith('src/classes/services/')) {
            assert.equal(entry.kind, 'Service');
            // Supporting types can share the declaration file of their owning service.
            const owner = types.get(file.slice('src/classes/services/'.length, -'.d.luau'.length));
            assert.equal(owner?.kind, 'Service', file);
            assert.equal(owner.source.file, file);
        } else if (file.startsWith('src/classes/')) {
            assert.equal(entry.kind, 'Class');
            assert.equal(file, 'src/classes/' + entry.name + '.d.luau');
        } else if (file.startsWith('src/datatypes/')) {
            assert.equal(entry.kind, 'DataType');
        }
        assert.notEqual(entry.kind, 'Type');
        assert.notEqual(entry.kind, 'Object');
    }
    for (const name of ['Widget', 'CursorOptions', 'Translate', 'InputSet', 'Constructor']) {
        assert.equal(types.get(name).kind, 'Class');
    }
});

test('Morrowind components, their namespace and supporting aliases share an interface group', () => {
    for (const name of ['Button', 'MorrowindUI', 'Picker', 'ScrollPanelOptions']) {
        const entry = types.get(name);
        assert.equal(entry.kind, 'Interface');
        assert.equal(entry.interfaceGroup, 'morrowind');
        assert.match(entry.source.file, /^src\/interfaces\/morrowind\//);
    }
    assert.equal(types.get('Frame').kind, 'Class');
    assert.equal(types.get('UI').kind, 'Namespace');
});

test('sandbox libraries expose constants and overloaded functions', () => {
    const libraries = spec.declarations.filter(entry => entry.kind === 'Library');
    assert.deepEqual(libraries.map(entry => entry.name).sort(), ['coroutine', 'math', 'os', 'string', 'table', 'utf8']);
    assert.deepEqual(types.get('os').functions.map(fn => fn.name).sort(), ['date', 'difftime', 'time']);
    assert.equal(member('utf8', 'properties', 'charpattern').type.name, 'string');
    const insert = member('table', 'functions', 'insert');
    assert.deepEqual(insert.parameters.map(p => p.name), ['values', 'value']);
    assert.deepEqual(insert.overloads[0].parameters.map(p => p.name), ['values', 'position', 'value']);
    assert.equal(member('math', 'functions', 'random').overloads.length, 2);
});

test('comments attach to named parameters and returns across methods and overloads', () => {
    const convert = member('lua', 'functions', 'tonumber');
    assert.equal(convert.description, 'Converts a value to a number.');
    assert.match(convert.parameters[1].description, /2 to 36/);
    assert.match(convert.returnDescription, /nil/);
    const rgb = member('Colors', 'methods', 'FromRGB');
    assert.equal(rgb.parameters[0].description, 'Red intensity.');
    const insert = member('table', 'functions', 'insert');
    assert.equal(insert.parameters[1].description, insert.overloads[0].parameters[2].description);
    assert.match(insert.overloads[0].parameters[1].description, /index/);
    assert.equal(insert.returnDescription, undefined);
});

test('properties, events and inherited methods preserve their signatures', () => {
    const size = member('Widget', 'properties', 'AbsoluteSize');
    assert.equal(size.readOnly, true);
    assert.equal(size.type.name, 'PixelVector');
    const event = member('Widget', 'events', 'PointerDown');
    assert.equal(event.type.arguments[0].name, 'InputEvent');
    const find = member('Widget', 'methods', 'FindFirstChildByName');
    assert.deepEqual(find.parameters.map(p => p.name), ['name']);
    assert.deepEqual(find.returns, [{ kind: 'Optional', value: { kind: 'Reference', name: 'Widget' } }]);
});

test('methods omit self, dot functions keep their arguments and comments survive', () => {
    const rgb = member('Colors', 'methods', 'FromRGB');
    assert.deepEqual(rgb.parameters.map(p => p.name), ['r', 'g', 'b']);
    assert.match(rgb.description, /255/);
    const sound = member('SoundService', 'functions', 'playSound');
    assert.equal(sound.parameters[0].name, 'id');
    const file = member('SoundService', 'methods', 'PlaySoundFile');
    assert.deepEqual(file.parameters.map(p => p.name), ['path']);
    assert.deepEqual(file.returns, [{ kind: 'Primitive', name: 'boolean' }]);
    const fonts = member('FontService', 'methods', 'GetFonts');
    assert.deepEqual(fonts.returns, [{ kind: 'Array', element: { kind: 'Primitive', name: 'string' } }]);
});

test('nested tables, generic packs and multiple returns remain structured', () => {
    const size = member('CursorOptions', 'properties', 'Size');
    assert.deepEqual(size.type.fields.map(field => field.name), ['X', 'Y']);
    const connect = member('Signal', 'methods', 'Connect');
    const callback = connect.parameters[0].type;
    assert.equal(callback.kind, 'Function');
    assert.equal(callback.parameters[0].type.kind, 'GenericPack');
    assert.equal(member('SaveService', 'methods', 'SaveSnapshot').returns.length, 2);
    assert.equal(member('SettingsService', 'properties', 'Video').type.kind, 'Intersection');
});

test('TES4 appearance, region and sound records retain their base classes and typed fields', () => {
    for (const [record, base, fields] of [
        ['TES4SkillRecord', 'Record', ['SkillIndex', 'SkillName', 'GoverningAttribute', 'Specialization',
            'UseValue1', 'UseValue2', 'ApprenticeMessage', 'JourneymanMessage', 'ExpertMessage', 'MasterMessage']],
        ['TES4NPCRecord', 'ActorRecord', ['Armorer', 'Speechcraft', 'RaceId', 'HairId', 'EyesId', 'HairColor', 'IsFemale']],
        ['TES4RaceRecord', 'Record', ['Description', 'HeadParts', 'FemaleBodyParts', 'SymmetricShapeWeights', 'FemaleTextureWeights']],
        ['TES4WearableRecord', 'ItemRecord', ['Slots', 'Armor', 'MaleModel', 'FemaleModel']],
        ['TES4HairRecord', 'Record', ['Texture', 'Flags']],
        ['TES4EyesRecord', 'Record', ['Texture', 'Flags']],
        ['TES4ExteriorCellRecord', 'Record', ['RegionIds', 'MapRegionId', 'SoundRegionId', 'WeatherRegionId']],
        ['TES4RegionRecord', 'Record', ['WorldspaceId', 'Sounds']],
        ['TES4SoundRecord', 'Record', ['File', 'Volume', 'MinDistance', 'MaxDistance', 'Loop', 'Spatial']],
    ]) {
        assert.equal(types.get(record).extends, base);
        for (const field of fields)
            assert.ok(member(record, 'properties', field));
    }
});

test('Morrowind creation methods carry their draft and record types', () => {
    for (const type of ['Potion', 'Spell', 'Enchantment']) {
        const collection = member('MorrowindRecords', 'properties', type + 's').type;
        assert.equal(collection.name, 'RecordDraftCollection');
        assert.deepEqual(collection.arguments.map(arg => arg.name), [type + 'Record', type + 'Draft']);
        assert.equal(member(type + 'Draft', 'properties', 'Effects').type.name, 'DraftEffects');
    }

    const origin = member('Record', 'properties', 'Origin');
    assert.equal(origin.readOnly, true);
    assert.equal(origin.type.kind, 'Union');
});

test('signal owner type expressions survive export', () => {
    const connect = member('Signal', 'methods', 'Connect');
    const owner = connect.parameters.find(param => param.name === 'owner');
    assert.equal(owner.type.value.name, 'typeof(Numidium.UI.Root)');
});

test('performance snapshots expose read-only timings and application shortcuts', () => {
    assert.equal(types.get('PerformanceService').kind, 'Service');
    assert.equal(member('PerformanceService', 'methods', 'GetSnapshot').returns[0].name, 'PerformanceSnapshot');
    for (const name of ['FrameTimes', 'GPU', 'LocalSimulation', 'Triangles', 'Resources']) {
        assert.equal(member('PerformanceSnapshot', 'properties', name).readOnly, true);
    }
    assert.ok(member('UserInputService', 'properties', 'ReservedKeyDown'));
    for (const field of ['Font', 'TextSize', 'TextColor'])
        assert.ok(member('TextBox', 'properties', field));
    for (const field of ['Color', 'Offset', 'Radius'])
        assert.ok(member('PreviewLight', 'properties', field));
    assert.ok(member('CameraService', 'methods', 'SetActorPreview'));
    assert.ok(member('UIService', 'methods', 'UsePassiveOverlayLayer'));
});

test('the shader inspector exposes ordered passes, diagnostics and game-local settings', () => {
    assert.equal(types.get('ShaderService').kind, 'Service');
    for (const name of ['GetEffects', 'SetChain', 'GetPreferences', 'SavePreferences', 'SetProfiling', 'GetTimings']) {
        assert.ok(member('ShaderService', 'methods', name));
    }
    assert.equal(member('ShaderService', 'methods', 'GetTimings').returns.length, 2);
    assert.ok(member('LightingService', 'methods', 'GetProfile'));
    for (const name of ['Parameters', 'Stage', 'Revision', 'Error']) {
        assert.ok(member('ShaderEffect', 'properties', name));
    }
});

test('game classes retain their inherited operations and typed records', () => {
    for (const game of ['Oblivion', 'Morrowind']) {
        assert.equal(types.get(game + 'Actor').extends, 'Actor');
        for (const kind of ['NPC', 'Creature']) {
            assert.equal(types.get(game + kind).extends, game + 'Actor');
            assert.equal(member(game + kind, 'properties', 'Record').type.value.name,
                (game === 'Oblivion' ? 'TES4' : '') + kind + 'Record');
        }
        for (const kind of ['Door', 'Container', 'Item', 'Equipment', 'Activator'])
            assert.equal(types.get(game + kind).extends, kind);
    }
    assert.equal(types.get('OblivionActorSkills').properties.length, 21);
    assert.equal(types.get('OblivionEquipment').properties.length, 16);
    assert.equal(member('OblivionActorAI', 'properties', 'CurrentPackage').type.value.name, 'TES4PackageRecord');
    assert.equal(member('OblivionActorCombat', 'properties', 'Target').type.value.name, 'OblivionActor');
    for (const name of ['Life', 'AI', 'Factions', 'Combat', 'Movement', 'Skills', 'Attributes', 'Dialogue'])
        assert.equal(member('OblivionActor', 'properties', name).type.name, 'OblivionActor' + name);
    for (const name of ['Damage', 'Kill', 'Resurrect'])
        member('OblivionActorLife', 'methods', name);
    assert.equal(member('OblivionActorLife', 'properties', 'Health').readOnly, true);
});
