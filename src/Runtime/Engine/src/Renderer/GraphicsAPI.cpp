#include "Engivix/Renderer/GraphicsAPI.h"

namespace Engivix {
    IGraphicsAPI* GraphicsAPI::s_Impl = nullptr;

    void GraphicsAPI::SetImpl(IGraphicsAPI* api) {
        s_Impl = api;
    }

    IGraphicsAPI* GraphicsAPI::GetImpl() {
        return s_Impl;
    }
}
