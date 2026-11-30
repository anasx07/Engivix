#pragma once
#include "Engivix/Core.h"
#include "Engivix/Renderer/ITexture.h"
#include <string>
#include <memory>
#include <vector>

namespace Engivix {

    class ENGIVIX_API Texture2D : public ITexture2D {
    public:
        Texture2D(const std::string& path);
        Texture2D(uint32_t width, uint32_t height);
        Texture2D(uint32_t width, uint32_t height, void* data, uint32_t channels);
        virtual ~Texture2D() override;

        virtual uint32_t GetWidth() const override { return m_Width; }
        virtual uint32_t GetHeight() const override { return m_Height; }
        virtual uint32_t GetRendererID() const override { return m_RendererID; }
        virtual const std::string& GetPath() const override { return m_Path; }

        virtual void Bind(uint32_t slot = 0) const override;
        virtual void SetData(void* data, uint32_t size) override;
        bool ResizeToMaxDimension(uint32_t maxDimension);

        virtual bool IsLoaded() const override { return m_IsLoaded; }
        uint32_t GetMipLevels() const { return m_MipLevels; }
        void SetMipLevels(uint32_t levels) { m_MipLevels = levels; }
        void SetPath(const std::string& path) { m_Path = path; }
        void SetDimensions(uint32_t width, uint32_t height) { m_Width = width; m_Height = height; }

        bool operator==(const Texture2D& other) const { return m_RendererID == other.m_RendererID; }

        // Bindless Textures
        virtual uint64_t GetBindlessHandle() const override;
        virtual void MakeResident() const override;
        virtual void MakeNonResident() const override;

        virtual size_t GetMemoryUsage() const override {
            if (m_Width == 0 || m_Height == 0) return sizeof(Texture2D);
            return sizeof(Texture2D) + static_cast<size_t>(m_Width) * static_cast<size_t>(m_Height) * 4ULL * 4ULL / 3ULL;
        }

    private:
        std::string m_Path;
        uint32_t m_Width = 0, m_Height = 0;
        uint32_t m_RendererID = 0;
        uint32_t m_InternalFormat = 0, m_DataFormat = 0;
        uint32_t m_MipLevels = 1;
        bool m_IsLoaded = false;
        std::shared_ptr<bool> m_Alive;
    };

    class ENGIVIX_API TextureCube : public ITextureCube {
    public:
        // Paths: Right, Left, Top, Bottom, Front, Back
        TextureCube(const std::vector<std::string>& paths);
        TextureCube(uint32_t resolution, bool isDepth = false);
        // Streaming constructor: 6 pre-decoded face buffers (each resolution*resolution*channels bytes)
        TextureCube(uint32_t resolution, const std::vector<void*>& faceData, uint32_t channels);
        virtual ~TextureCube() override;

        virtual void Bind(uint32_t slot = 0) const override;
        virtual uint32_t GetRendererID() const override { return m_RendererID; }
        virtual uint32_t GetWidth() const override { return m_Resolution; }
        virtual uint32_t GetHeight() const override { return m_Resolution; }
        virtual const std::vector<std::string>& GetPaths() const override { return m_Paths; }

        // Bindless Textures
        virtual uint64_t GetBindlessHandle() const override;
        virtual void MakeResident() const override;
        virtual void MakeNonResident() const override;

        virtual size_t GetMemoryUsage() const override {
            if (m_Resolution == 0) return sizeof(TextureCube);
            return sizeof(TextureCube) + 6ULL * static_cast<size_t>(m_Resolution) * static_cast<size_t>(m_Resolution) * 4ULL * 4ULL / 3ULL;
        }

    private:
        uint32_t m_RendererID = 0;
        uint32_t m_Resolution = 0;
        std::vector<std::string> m_Paths;
        std::shared_ptr<bool> m_Alive;
    };

    // Texture3D — volume texture, loaded from a horizontal strip image
    // (strip layout: total image width = face_width * depth, height = face_height)
    class ENGIVIX_API Texture3D : public ITexture3D {
    public:
        // Construct from a pre-decoded strip buffer (width * height * depth * channels bytes)
        Texture3D(uint32_t width, uint32_t height, uint32_t depth, void* data, uint32_t channels);
        // Convenience: load from a horizontal-strip image file
        Texture3D(const std::string& path, uint32_t depth);
        virtual ~Texture3D() override;

        virtual uint32_t GetWidth()  const override { return m_Width; }
        virtual uint32_t GetHeight() const override { return m_Height; }
        virtual uint32_t GetDepth()  const override { return m_Depth; }
        virtual uint32_t GetRendererID() const override { return m_RendererID; }
        virtual const std::string& GetPath() const override { return m_Path; }

        virtual void Bind(uint32_t slot = 0) const override;

        // Bindless Textures
        virtual uint64_t GetBindlessHandle() const override;
        virtual void MakeResident() const override;
        virtual void MakeNonResident() const override;

        virtual size_t GetMemoryUsage() const override {
            if (m_Width == 0 || m_Height == 0 || m_Depth == 0) return sizeof(Texture3D);
            return sizeof(Texture3D) + static_cast<size_t>(m_Width) * static_cast<size_t>(m_Height) * static_cast<size_t>(m_Depth) * 4ULL;
        }

    private:
        std::string m_Path;
        uint32_t m_Width = 0, m_Height = 0, m_Depth = 0;
        uint32_t m_RendererID = 0;
        std::shared_ptr<bool> m_Alive;
    };

}


