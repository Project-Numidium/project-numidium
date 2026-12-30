// Wetness is driven by the game. The top-down depth pass only determines
// exposure, independent of the current sun direction or shadow settings.
float poolNoise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f*f*(3-2*f);
    vec4 x = vec4(i.x,i.x+1,i.x,i.x+1);
    vec4 y = vec4(i.y,i.y,i.y+1,i.y+1);
    vec4 hash = fract(52.982*fract(x*.06711056+y*.00583715));
    return mix(mix(hash.x,hash.y,f.x),mix(hash.z,hash.w,f.x),f.y);
}

vec2 rainFilm(vec3 position, vec3 normal)
{
    float layer = atmosphere.origin.w;
    if (layer < 0 || atmosphere.surface.x <= 0) return vec2(0);
    float slope = dot(normal,atmosphere.waterPlane.xyz);
    vec3 clip = (atmosphere.lightClip[int(layer)] * vec4(position,1)).xyz;
    float edge = smoothstep(.83,1,max(abs(clip.x),abs(clip.y)));
    vec4 roofs = textureGather(shadowDepth,vec3(.5+.5*clip.xy,layer));
    float shelter = dot(smoothstep(vec4(.00045),vec4(.001),roofs-clip.z),vec4(.25));
    float film = atmosphere.surface.x * (1-shelter*(1-edge)) * smoothstep(-.3,.8,slope);
    float pool = 0;
    if (slope > .92 && atmosphere.surface.y > 0 && film > .18)
    {
        mat3 axes = mat3(atmosphere.worldAxis[0].xyz,atmosphere.worldAxis[1].xyz,atmosphere.worldAxis[2].xyz);
        vec2 p = (atmosphere.origin.xyz + axes*position).xy;
        float patches = .7*poolNoise(p/94) + .3*poolNoise(p/26);
        pool = atmosphere.surface.y * smoothstep(.92,.998,slope)
            * smoothstep(.72,.9,patches+.38*film) * (1-edge);
    }
    return vec2(film,pool);
}

// GGX with Schlick Fresnel and Smith masking. Relative to diffuse / pi.
vec3 microfacet(vec3 n, vec3 l, vec3 v, vec3 f0, float roughness)
{
    float nl = dot(n,l);
    if (nl <= 0) return vec3(0);
    vec3 h = l+v;
    h *= inversesqrt(max(dot(h,h),1e-8));
    float a = max(.035,roughness*roughness);
    float nh = clamp(dot(n,h),0,1);
    float d = 1+(a*a-1)*nh*nh;
    float k = .5*a;
    float g = .25 / (mix(max(dot(n,v),0),1,k)*mix(nl,1,k));
    vec3 f = mix(f0,vec3(1),pow(1-clamp(dot(v,h),0,1),5));
    return f * min(14,nl*g*a*a/(d*d));
}

float reflectionMask(float smoothness, float nv)
{
    if (atmosphere.leaves.z+atmosphere.leaves.w == 0) return 1;
    return 1-clamp(smoothness*(.35+.65*pow(1-clamp(nv,0,1),4)),0,1);
}
