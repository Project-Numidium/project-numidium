#ifndef NUMIDIUM_COMPONENTS_SDLUTIL_GL4ESINIT_H
#define NUMIDIUM_COMPONENTS_SDLUTIL_GL4ESINIT_H
#ifdef NUMIDIUM_GL4ES_MANUAL_INIT
#include <SDL3/SDL_video.h>

// Must be called once SDL video mode has been set,
// which creates a context.
//
// GL4ES can then query the context for features and extensions.
extern "C" void numidium_gl4es_init(SDL_Window* window);

#endif // NUMIDIUM_GL4ES_MANUAL_INIT
#endif // NUMIDIUM_COMPONENTS_SDLUTIL_GL4ESINIT_H
