#ifndef NUMIDIUM_APPS_OPENCS_MODEL_PREFS_ENUMVALUEVIEW_H
#define NUMIDIUM_APPS_OPENCS_MODEL_PREFS_ENUMVALUEVIEW_H

#include <string_view>

namespace CSMPrefs
{
    struct EnumValueView
    {
        std::string_view mValue;
        std::string_view mTooltip;
    };
}

#endif
