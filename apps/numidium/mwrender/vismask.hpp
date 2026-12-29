#ifndef NUMIDIUM_MWRENDER_VISMASK_H
#define NUMIDIUM_MWRENDER_VISMASK_H

namespace MWRender
{

    /// Bit flags shared by scene placement, presentation, picking and simulation.
    /// Mask_Scene gates the 3D scene. Individual bits select the participating categories.
    enum VisMask : unsigned int
    {
        Mask_UpdateVisitor = 0x1,

        // child of Scene
        Mask_Effect = (1 << 1),
        Mask_Debug = (1 << 2),
        Mask_Actor = (1 << 3),
        Mask_Player = (1 << 4),
        Mask_Sky = (1 << 5),
        Mask_Water = (1 << 6), // choose Water or SimpleWater depending on detail required
        Mask_SimpleWater = (1 << 7),
        Mask_Terrain = (1 << 8),
        Mask_FirstPerson = (1 << 9),
        Mask_Object = (1 << 10),
        Mask_Static = (1 << 11),

        // child of Sky
        Mask_Sun = (1 << 12),
        Mask_WeatherParticles = (1 << 13),

        // top level masks
        Mask_Scene = (1 << 14),
        Mask_GUI = (1 << 15),

        // Set on a ParticleSystem Drawable
        Mask_ParticleSystem = (1 << 16),

        // Set on cameras within the main scene graph
        Mask_RenderToTexture = (1 << 17),

        Mask_PreCompile = (1 << 18),

        // Light-only placements, including transient effects
        Mask_Lighting = (1 << 19),

        Mask_Groundcover = (1 << 20),

        // Stand-in billboards for distant objects, drawn like statics but kept out of the shadow pass
        Mask_Billboard = (1 << 21),
    };

    constexpr inline unsigned int sUiOnlyMask = Mask_GUI | Mask_PreCompile;

    // Defines masks to remove when using ToggleWorld command
    constexpr inline unsigned int sToggleWorldMask
        = Mask_Actor | Mask_Terrain | Mask_Object | Mask_Static | Mask_Groundcover | Mask_Billboard;

}

#endif
