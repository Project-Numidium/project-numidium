#ifndef MWLUA_ANIMATIONBINDINGS_H
#define MWLUA_ANIMATIONBINDINGS_H

namespace MWLua
{
    struct Context;

    void pushAnimationPackage(const Context& context);
    void pushWorldVfxBindings(const Context& context);
}

#endif // MWLUA_ANIMATIONBINDINGS_H
