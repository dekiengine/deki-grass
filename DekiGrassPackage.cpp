// Package entry point for deki-grass.
#include "DekiGrassAPI.h"
#include <deki/interop/Plugin.h>

extern void DekiGrassRegisterComponents();
extern int DekiGrassGetAutoComponentCount();
extern const Deki::ComponentMeta* DekiGrassGetAutoComponentMeta(int index);

#ifdef DEKI_EDITOR

static bool s_GrassRegistered = false;

extern "C"
{
    DEKI_GRASS_API int DekiGrassEnsureRegistered()
    {
        if (s_GrassRegistered)
        {
            return ::DekiGrassGetAutoComponentCount();
        }
        s_GrassRegistered = true;
        ::DekiGrassRegisterComponents();
        return ::DekiGrassGetAutoComponentCount();
    }

    DEKI_PLUGIN_API const char* DekiPluginGetName()
    {
        return "Deki Grass Package";
    }
    DEKI_PLUGIN_API const char* DekiPluginGetVersion()
    {
#ifdef DEKI_PACKAGE_VERSION
        return DEKI_PACKAGE_VERSION;
#else
        return "0.0.0-dev";
#endif
    }
    DEKI_PLUGIN_API int DekiPluginInit()
    {
        return 0;
    }
    DEKI_PLUGIN_API void DekiPluginShutdown()
    {
        s_GrassRegistered = false;
    }
    DEKI_PLUGIN_API int DekiPluginGetComponentCount()
    {
        return ::DekiGrassGetAutoComponentCount();
    }
    DEKI_PLUGIN_API const Deki::ComponentMeta* DekiPluginGetComponentMeta(int index)
    {
        return ::DekiGrassGetAutoComponentMeta(index);
    }
    DEKI_PLUGIN_API void DekiPluginRegisterComponents()
    {
        DekiGrassEnsureRegistered();
    }
}  // extern "C"

#endif  // DEKI_EDITOR
