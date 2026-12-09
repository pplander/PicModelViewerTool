#include "core/GdalInit.h"

#include <gdal_priv.h>

void ensureGdalRegistered()
{
    static bool registered = false;
    if (!registered)
    {
        GDALAllRegister();
        registered = true;
    }
}

void shutdownGdal()
{
    GDALDestroyDriverManager();
    VSICleanupFileManager();
}
