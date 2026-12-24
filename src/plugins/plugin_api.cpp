#include "plugins/plugin_api.h"

namespace quark
{
    namespace plugin_api
    {
        EPluginLoadStatus CheckVersion(int pluginVersion, int hostVersion)
        {
            const int pluginMajor = pluginVersion / PLUGIN_API_VERSION_SCALE;
            const int hostMajor = hostVersion / PLUGIN_API_VERSION_SCALE;
            if (pluginMajor < hostMajor)
            {
                return EPluginLoadStatus::API_OUTDATED;
            }
            return pluginVersion > hostVersion ? EPluginLoadStatus::API_TOO_NEW : EPluginLoadStatus::LOADED;
        }

        std::string FormatVersion(int version)
        {
            return std::to_string(version / PLUGIN_API_VERSION_SCALE) + "." +
                std::to_string(version % PLUGIN_API_VERSION_SCALE);
        }
    } // plugin_api
} // quark
