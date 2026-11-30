#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/UUID.h"
#include "Engivix/Core/RefCounted.h"

namespace Engivix {
    class ENGIVIX_API Asset : public RefCounted {
    public:
        AssetHandle Handle = 0;
        virtual ~Asset() = default;
        virtual size_t GetMemoryUsage() const { return sizeof(*this); }
    };
}
