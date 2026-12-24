#include "test_harness.h"

#include "plugins/plugin_api.h"

#include <cstddef>

TEST(plugin_api, accepts_the_same_and_older_minor_versions)
{
    CHECK(quark::plugin_api::CheckVersion(2003, 2003) == EPluginLoadStatus::LOADED);
    CHECK(quark::plugin_api::CheckVersion(2000, 2003) == EPluginLoadStatus::LOADED);
    CHECK(quark::plugin_api::CheckVersion(PLUGIN_API_VERSION) == EPluginLoadStatus::LOADED);
}

TEST(plugin_api, rejects_other_major_and_newer_minor_versions)
{
    CHECK(quark::plugin_api::CheckVersion(1009, 2003) == EPluginLoadStatus::API_OUTDATED);
    CHECK(quark::plugin_api::CheckVersion(0, 2003) == EPluginLoadStatus::API_OUTDATED);
    CHECK(quark::plugin_api::CheckVersion(2004, 2003) == EPluginLoadStatus::API_TOO_NEW);
    CHECK(quark::plugin_api::CheckVersion(3000, 2003) == EPluginLoadStatus::API_TOO_NEW);
}

TEST(plugin_api, formats_versions)
{
    CHECK(quark::plugin_api::FormatVersion(1000) == "1.0");
    CHECK(quark::plugin_api::FormatVersion(2013) == "2.13");
}

TEST(plugin_api, context_layout_matches_the_declared_version)
{
    CHECK(PLUGIN_API_VERSION == 1000);
    CHECK(sizeof(SPlugin) == 48);
    CHECK(offsetof(SPluginContext, pfnSceneRaycast) + sizeof(void*) == sizeof(SPluginContext));
    CHECK(sizeof(SPluginContext) == 2768);
}
