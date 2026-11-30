#pragma once
#include "Engivix/Core.h"
#include <string>

namespace Engivix {
    ENGIVIX_API std::string LoadNVRHIHLSLSource(const char* vfsRelPath, const char* embeddedFallback);
    ENGIVIX_API unsigned char* LoadNVRHITextureRGBA(const std::string& rawPath, int& width, int& height);

    ENGIVIX_API std::string LoadStandardPBRSource();
    ENGIVIX_API std::string LoadDeferredShadingSource();
    ENGIVIX_API std::string LoadPostProcessSource();
}
