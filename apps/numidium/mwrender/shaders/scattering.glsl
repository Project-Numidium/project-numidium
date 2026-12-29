// Broad haze and a tighter forward lobe around the visible disc. The
// Henyey-Greenstein phase is scaled to unit peak so art controls stay bounded.
float sunPhase(float cosine)
{
    float mu = clamp(cosine,0,1);
    const float g = .78;
    float ratio = (1-g)*(1-g)/((1-g)*(1-g)+2*g*(1-mu));
    return mu*mu*(.12+.88*ratio*sqrt(ratio));
}
