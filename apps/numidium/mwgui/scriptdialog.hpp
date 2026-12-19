#pragma once

#include <string>
#include <vector>

namespace MWGui
{
    struct ScriptDialog
    {
        std::string mTitle;
        std::string mText;
        std::vector<std::string> mOptions;
        bool mCanClose = true;
        bool mHours = false;
        int mDisposition = -1;
    };
}
