#pragma once
#include "Engivix/Renderer/GraphicsAPI.h"
#include "Engivix/Renderer/GPUProfiler.h"

namespace Engivix {

    // RAII scoped GPU debug group & hardware timer pass
    class GPUMarker {
    public:
        explicit GPUMarker(const char* name) : m_Name(name ? name : "Pass") {
            GraphicsAPI::PushDebugGroup(GL_DEBUG_SOURCE_APPLICATION, 0, -1, m_Name);
            GPUProfiler::Get().BeginPass(m_Name);
        }
        ~GPUMarker() {
            GPUProfiler::Get().EndPass(m_Name);
            GraphicsAPI::PopDebugGroup();
        }
        GPUMarker(const GPUMarker&) = delete;
        GPUMarker& operator=(const GPUMarker&) = delete;
    private:
        const char* m_Name;
    };

    #define ENG_GPU_MARKER(name) GPUMarker _gpuMarker##__LINE__(name)
    #define ENG_GPU_SCOPE(name)  GPUMarker _gpuScope(name)

}
