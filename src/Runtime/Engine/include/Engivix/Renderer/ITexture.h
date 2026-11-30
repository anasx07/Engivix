#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/Asset.h"
#include <string>
#include <vector>

namespace Engivix {

    class ENGIVIX_API ITexture : public Asset {
    public:
        virtual ~ITexture() = default;

        virtual uint32_t GetWidth() const = 0;
        virtual uint32_t GetHeight() const = 0;
        virtual uint32_t GetRendererID() const = 0;
        virtual void Bind(uint32_t slot = 0) const = 0;

        // Bindless Textures
        virtual uint64_t GetBindlessHandle() const { return 0; }
        virtual void MakeResident() const {}
        virtual void MakeNonResident() const {}

        virtual size_t GetMemoryUsage() const override { return sizeof(*this); }
    };

    class ENGIVIX_API ITexture2D : public ITexture {
    public:
        virtual ~ITexture2D() = default;

        virtual const std::string& GetPath() const = 0;
        virtual void SetData(void* data, uint32_t size) = 0;
        virtual bool IsLoaded() const = 0;
    };

    class ENGIVIX_API ITextureCube : public ITexture {
    public:
        virtual ~ITextureCube() = default;

        virtual const std::vector<std::string>& GetPaths() const = 0;
    };

    class ENGIVIX_API ITexture3D : public ITexture {
    public:
        virtual ~ITexture3D() = default;

        virtual uint32_t GetDepth() const = 0;
        virtual const std::string& GetPath() const = 0;
    };

}
