/*
  Project Numidium - The completely unofficial reimplementation of Morrowind
  Copyright (C) 2008-2010  Nicolay Korslund
  Email: < korslund@gmail.com >
  WWW: https://openmw.org/

  This file (nif_types.h) is part of the Project Numidium package.

  Project Numidium is distributed as free software: you can redistribute it
  and/or modify it under the terms of the GNU General Public License
  version 3, as published by the Free Software Foundation.

  This program is distributed in the hope that it will be useful, but
  WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
  General Public License for more details.

  You should have received a copy of the GNU General Public License
  version 3 along with this program. If not, see
  https://www.gnu.org/licenses/ .

 */

#ifndef NUMIDIUM_COMPONENTS_NIF_NIFTYPES_HPP
#define NUMIDIUM_COMPONENTS_NIF_NIFTYPES_HPP

#include <components/misc/vector.hpp>
#include <glm/gtc/quaternion.hpp>

// Common types used in NIF files

namespace Nif
{

    struct Matrix3
    {
        float mValues[3][3];

        Matrix3()
        {
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    mValues[i][j] = (i == j) ? 1.f : 0.f;
        }

        bool isIdentity() const
        {
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    if ((i == j) != (mValues[i][j] == 1))
                        return false;
            return true;
        }

    };

    struct NiTransform
    {
        Matrix3 mRotation; // this can contain scale components too, including negative and nonuniform scales
        Misc::Vec3f mTranslation;
        float mScale;

        glm::mat4 matrix() const
        {
            glm::mat4 transform(1.f);
            transform[3] = glm::vec4(mTranslation.x(), mTranslation.y(), mTranslation.z(), 1.f);
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    transform[j][i] = mRotation.mValues[i][j] * mScale;
            return transform;
        }

        bool isIdentity() const { return mRotation.isIdentity() && mTranslation == Misc::Vec3f() && mScale == 1.f; }

        static const NiTransform& getIdentity()
        {
            static const NiTransform identity = { Matrix3(), Misc::Vec3f(), 1.0f };
            return identity;
        }
    };

    struct NiQuatTransform
    {
        Misc::Vec3f mTranslation;
        glm::dquat mRotation;
        float mScale;

        bool isIdentity() const { return mTranslation == Misc::Vec3f() && mRotation == glm::dquat() && mScale == 1.f; }

        static const NiQuatTransform& getIdentity()
        {
            static const NiQuatTransform identity = { Misc::Vec3f(), glm::dquat(), 1.f };
            return identity;
        }
    };

} // Namespace
#endif
