#ifndef NUMIDIUM_NIF_MATERIALRULES_H
#define NUMIDIUM_NIF_MATERIALRULES_H

#include "niffile.hpp"

#include <components/vfs/pathutil.hpp>

namespace Nif
{
    // The early Gamebryo format uses the last suffix as a diffuse variant.
    // Some assets omit both user version fields, so use the stream version.
    inline bool usesVariantNormals(unsigned version)
    {
        return version >= 0x0a000000 && version <= NIFFile::VER_OB;
    }

    inline VFS::Path::Normalized variantNormal(VFS::Path::NormalizedView base)
    {
        const auto stem = base.stem();
        VFS::Path::Normalized name(base.parent());
        name /= std::string(stem.substr(0, stem.rfind('_'))) + "_n";
        name.append(base.extension());
        return name;
    }

    template <class V>
    void applyMaterialRules(V& diffuse, V& ambient, V& specular, bool variant, bool bump, bool unlit)
    {
        if (variant)
        {
            if (bump)
            {
                diffuse = V(1, 1, 1, diffuse.w);
                ambient = V(1, 1, 1, ambient.w);
                specular = V(1, 1, 1, specular.w);
            }
            else
                specular = V(0, 0, 0, 0);
        }
        if (unlit && !(variant && bump))
        {
            diffuse = V(0, 0, 0, diffuse.w);
            ambient = specular = V(0, 0, 0, 0);
        }
    }
}
#endif
