#ifndef NUMIDIUM_MWRENDER_VSGWINDOW_HPP
#define NUMIDIUM_MWRENDER_VSGWINDOW_HPP

#include <components/files/collections.hpp>

#include <string>
#include <vector>

namespace MWRender
{
    struct VsgOptions
    {
        bool mSmokeTest = false;
        std::filesystem::path mScreenshots;
        Files::PathContainer mData;
        std::vector<std::string> mArchives;
        std::vector<std::string> mContent;
        std::string mCell;
        std::string mEncoding;
        std::string mCamera;
    };

    int runVsgWindow(const VsgOptions& options);
}

#endif
