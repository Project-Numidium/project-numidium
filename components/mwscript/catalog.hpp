#pragma once

#include <map>
#include <set>
#include <string>

namespace MWScriptServer
{
    // Keys use TES3's case-insensitive identifiers. Only the server retains source.
    struct Catalog
    {
        struct BodyPart
        {
            std::string mRace;
            bool mFemale;
            bool mHair;
        };
        std::map<std::string, BodyPart> mBodyParts;

        struct Global
        {
            char mType;
            double mValue;
        };
        std::map<std::string, std::string> mScripts;
        std::map<std::string, std::string> mAttachments;
        std::map<std::string, Global> mGlobals;
        std::set<std::string> mRecords;
        std::set<std::string> mStartScripts;
        std::map<std::string, std::map<std::string, std::string>> mOptions;
    };
}
