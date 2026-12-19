#ifndef NUMIDIUM_COMPONENTS_FILES_QTCONFIGPATH_H
#define NUMIDIUM_COMPONENTS_FILES_QTCONFIGPATH_H

#include "configurationmanager.hpp"
#include "qtconversion.hpp"

#include <QString>

namespace Files
{
    inline QString getUserConfigPathQString(const Files::ConfigurationManager& cfgMgr)
    {
        return Files::pathToQString(cfgMgr.getUserConfigPath() / numidiumCfgFile);
    }

    inline QStringList getActiveConfigPathsQString(const Files::ConfigurationManager& cfgMgr)
    {
        const auto& activePaths = cfgMgr.getActiveConfigPaths();
        QStringList result;
        result.reserve(static_cast<int>(activePaths.size()));
        for (const auto& path : activePaths)
            result.append(Files::pathToQString(path / numidiumCfgFile));
        return result;
    }
}

#endif // NUMIDIUM_COMPONENTS_FILES_QTCONFIGPATH_H
