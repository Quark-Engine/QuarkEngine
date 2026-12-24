#ifndef __PLUGINS_PLUGIN_API_H__
#define __PLUGINS_PLUGIN_API_H__

#include "plugins/plugin.h"

#include <string>

enum class EPluginLoadStatus
{
    LOADED,
    LIBRARY_ERROR,
    NO_ENTRY_POINT,
    API_MISSING,
    API_OUTDATED,
    API_TOO_NEW
};

namespace quark
{
    namespace plugin_api
    {
        EPluginLoadStatus CheckVersion(int pluginVersion, int hostVersion = PLUGIN_API_VERSION);
        std::string FormatVersion(int version);
    } // plugin_api
} // quark

#endif // __PLUGINS_PLUGIN_API_H__
