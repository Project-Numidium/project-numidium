// Compatibility rain rings with runtime detail selection.
const float RAIN_RIPPLE_GAPS = 10.0;
const float RAIN_RIPPLE_RADIUS = 0.2;

float scramble(float x, float z)
{
    return fract(pow(fract(x)*3.0+1.0, z));
}

vec2 randOffset(vec2 c, float time)
{
    time = fract(time/1000.0);
    c = vec2(c.x * c.y /  8.0 + c.y * 0.3 + c.x * 0.2,
           c.x * c.y / 14.0 + c.y * 0.5 + c.x * 0.7);
    c.x *= scramble(scramble(time + c.x/1000.0, 4.0), 3.0) + 1.0;
    c.y *= scramble(scramble(time + c.y/1000.0, 3.5), 3.0) + 1.0;
    return fract(c);
}

float randPhase(vec2 c)
{
    return fract((c.x * c.y) /  (c.x + c.y + 0.1));
}

float blip(float x)
{
    x = max(0.0, 1.0-x*x);
    return x*x*x;
}

float blipDerivative(float x)
{
    x = clamp(x, -1.0, 1.0);
    float n = x*x-1.0;
    return -6.0*x*n*n;
}

const float RAIN_RING_TIME_OFFSET = 1.0/6.0;

vec4 circle(vec2 coords, vec2 corner, float time)
{
    vec2 center = .5 + (.5-RAIN_RIPPLE_RADIUS)*(2*randOffset(corner,floor(time))-1);
    float phase = fract(time);
    vec2 offset = coords-center;
    float ring = (phase-length(offset)/RAIN_RIPPLE_RADIUS)/RAIN_RING_TIME_OFFSET-1;
    if (ring < -1 || ring > 1) return vec4(0);

    float energy = 1-phase;
    float height = blip(ring*2+.5)*energy*energy;
    if (fx.enabled.w == 0) return vec4(0,0,0,height);

    float rangeLimit = blip(min(0,ring));
    vec2 slope = -offset*blipDerivative(ring)*5*energy*energy;
    vec3 normal = normalize(vec3(slope,.5))*energy*rangeLimit;
    normal.z *= rangeLimit;
    return vec4(normal,height);
}

vec4 rain(vec2 uv, float time)
{
    uv *= RAIN_RIPPLE_GAPS;
    vec2 f = fract(uv), cell = floor(uv);
    float t = time*1.2 + randPhase(cell);
    vec4 a = circle(f,cell,t);
    if (fx.enabled.w == 0) return a*1.5;
    vec4 b = circle(f,cell,t-RAIN_RING_TIME_OFFSET);
    vec4 c = circle(f,cell,t-2*RAIN_RING_TIME_OFFSET);
    vec4 d = circle(f,cell,t-3*RAIN_RING_TIME_OFFSET);
    return vec4(a.xy-b.xy/2+c.xy/4-d.xy/8, a.z+b.z/2+c.z/4+d.z/8, (a.w+c.w/8)*1.5);
}

vec4 rainCombined(vec2 uv, float time)
{
    vec2 rotated = mat2(.4,.7,-.7,.4)*uv;
    vec4 result = rain(uv,time) + rain(rotated+vec2(1.2,3),time);
    if (fx.enabled.w == 2)
        result += rain(uv*.75+vec2(3.7,18.9),time)
            + rain(uv*.9+vec2(5.7,30.1),time)
            + rain(uv+vec2(10.5,5.7),time);
    return result;
}
