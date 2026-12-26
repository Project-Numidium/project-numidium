local events = {}
local function Signal()
    return { Connect = function(self, callback) self.Fire = callback end }
end

local function Records(data)
    return { Get = function(_, id) return data[id] end }
end

local function Effect()
    return {
        Red = 255, Green = 0, Blue = 0, BoltId = '', SchoolId = 'Destruction', BoltSoundId = '',
        AreaId = '', AreaSoundId = '', ParticleTexture = 'flame.dds',
    }
end

local renderer = { Destroyed = 0 }
function renderer:CreateModel(path)
    local model = { Path = path, Parts = {}, Sounds = {} }
    self.Last = model
    function model:SetPose(position, velocity)
        self.Position, self.Velocity = position, velocity
    end
    function model:Destroy() renderer.Destroyed += 1 end
    function model:SetLight(color) self.Light = color end
    function model:SetGlow(color) self.Glow = color end
    function model:LoopSound(sound) table.insert(self.Sounds, sound) end
    function model:Attach(node, mesh) self.Parts[node] = mesh end
    return model
end

function renderer:EmitWaterRipple(position) self.Ripple = position end
function renderer:PlayEffectAt(path, position, scale) self.Scale = scale end

return {
    Events = events,
    Vector3 = Numidium.Vector3,
    Morrowind = { Records = {
        Weapons = Records({
            arrow = { Model = 'arrow.nif', EnchantmentId = 'flame' },
            VFX_DefaultBolt = { Model = 'bolt.nif' },
            VFX_Multiple2 = { Model = 'multiple.nif' },
        }),
        Enchantments = Records({ flame = { Effects = { { EffectId = 'FireDamage' } } } }),
        MagicEffects = Records({ FireDamage = Effect(), FrostDamage = Effect() }),
        Statics = Records({ VFX_DefaultArea = { Model = 'area.nif' } }),
    } },
    Services = {
        RenderService = renderer,
        ProjectileService = require('flight'),
        UIService = { IsPaused = function(self) return self.Paused end },
        SoundService = { PlaySoundAt = function(self, sound) self.Last = sound end },
        RunService = { PreRender = Signal(), Stopping = Signal() },
        ReplicationService = {
            GetEvent = function(_, name)
                events[name] = Signal()
                return { OnClientEvent = events[name] }
            end,
        },
    },
}
