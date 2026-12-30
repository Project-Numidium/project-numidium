// Broad haze and a tighter forward lobe around the visible disc. The
// Henyey-Greenstein phase is scaled to unit peak so art controls stay bounded.
float sunPhase(float cosine)
{
    float mu = clamp(cosine,0,1);
    const float g = .78;
    float ratio = (1-g)*(1-g)/((1-g)*(1-g)+2*g*(1-mu));
    return mu*mu*(.12+.88*ratio*sqrt(ratio));
}

// Use the same horizon colour in sky, fog and reflections. Attenuate
// the forward lobe with the game's visible sun, including weather fades.
vec3 airLight(vec3 color, vec3 sun, float cosine, float altitude, float visibility, float strength)
{
    float mu = max(0,cosine);
    float high = smoothstep(0,.65,altitude);
    vec3 tint = mix(vec3(.90,.98,1.16),vec3(.52,.80,1.25),high);
    vec3 scattered = color*tint + sun*(.26*visibility*mu*mu*mu*mu);
    return mix(color,scattered,strength);
}

vec2 cloudUV(vec3 direction)
{
    return .5+.5*direction.xy/(1+max(0,direction.z));
}

// Single scattering with different extinction lengths for red, green
// and blue light. Keep the authored colour as the boundary radiance.
vec3 scatterAir(vec3 base, vec3 sun, float mu, float altitude, float daylight, float amount)
{
    if (amount <= 0) return base;
    vec3 beta = vec3(.19,.37,.72);
    float path = 1/(.16+max(0,altitude));
    vec3 transmission = exp(-beta*path);
    float rayleigh = .375*(1+mu*mu);
    vec3 radiance = sun*daylight*(rayleigh+sunPhase(mu)*.74);
    return mix(base,base*transmission+(1-transmission)*(.68*base+radiance),amount);
}
