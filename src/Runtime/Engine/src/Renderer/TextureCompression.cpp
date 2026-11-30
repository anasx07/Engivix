#include "Engivix/Renderer/TextureCompression.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/Service.h"
#include "Engivix/Core/TaskScheduler.h"
#include <stb_image.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>

namespace Engivix {

    namespace {
        constexpr uint32_t kDDSMagic = 0x20534444u; // "DDS "
        constexpr uint32_t kFourCC_DX10 = 0x30315844u; // "DX10"
        constexpr uint32_t kFourCC_DXT1 = 0x31545844u; // "DXT1"
        constexpr uint32_t kFourCC_DXT3 = 0x33545844u; // "DXT3"
        constexpr uint32_t kFourCC_DXT5 = 0x35545844u; // "DXT5"
        constexpr uint32_t kFourCC_ATI1 = 0x31495441u; // "ATI1" / BC4
        constexpr uint32_t kFourCC_BC4U = 0x55344342u; // "BC4U"
        constexpr uint32_t kFourCC_ATI2 = 0x32495441u; // "ATI2" / BC5
        constexpr uint32_t kFourCC_BC5U = 0x55354342u; // "BC5U"

        constexpr uint32_t kDDSD_CAPS        = 0x1u;
        constexpr uint32_t kDDSD_HEIGHT      = 0x2u;
        constexpr uint32_t kDDSD_WIDTH       = 0x4u;
        constexpr uint32_t kDDSD_PITCH       = 0x8u;
        constexpr uint32_t kDDSD_PIXELFORMAT = 0x1000u;
        constexpr uint32_t kDDSD_MIPMAPCOUNT = 0x20000u;
        constexpr uint32_t kDDSD_LINEARSIZE  = 0x80000u;

        constexpr uint32_t kDDPF_FOURCC = 0x4u;
        constexpr uint32_t kDDPF_RGB    = 0x40u;
        constexpr uint32_t kDDPF_ALPHAPIXELS = 0x1u;

        constexpr uint32_t kDDSCAPS_COMPLEX = 0x8u;
        constexpr uint32_t kDDSCAPS_TEXTURE = 0x1000u;
        constexpr uint32_t kDDSCAPS_MIPMAP  = 0x400000u;

        constexpr uint32_t kDXGI_FORMAT_R8G8B8A8_UNORM      = 28u;
        constexpr uint32_t kDXGI_FORMAT_R8G8B8A8_UNORM_SRGB = 29u;
        constexpr uint32_t kDXGI_FORMAT_BC1_UNORM           = 71u;
        constexpr uint32_t kDXGI_FORMAT_BC1_UNORM_SRGB      = 72u;
        constexpr uint32_t kDXGI_FORMAT_BC3_UNORM           = 77u;
        constexpr uint32_t kDXGI_FORMAT_BC3_UNORM_SRGB      = 78u;
        constexpr uint32_t kDXGI_FORMAT_BC4_UNORM           = 80u;
        constexpr uint32_t kDXGI_FORMAT_BC5_UNORM           = 83u;
        constexpr uint32_t kDXGI_FORMAT_BC7_UNORM           = 98u;
        constexpr uint32_t kDXGI_FORMAT_BC7_UNORM_SRGB      = 99u;

        struct DDSPixelFormat {
            uint32_t Size = 32;
            uint32_t Flags = 0;
            uint32_t FourCC = 0;
            uint32_t RGBBitCount = 0;
            uint32_t RBitMask = 0;
            uint32_t GBitMask = 0;
            uint32_t BBitMask = 0;
            uint32_t ABitMask = 0;
        };

        struct DDSHeader {
            uint32_t Size = 124;
            uint32_t Flags = 0;
            uint32_t Height = 0;
            uint32_t Width = 0;
            uint32_t PitchOrLinearSize = 0;
            uint32_t Depth = 1;
            uint32_t MipMapCount = 1;
            uint32_t Reserved1[11]{};
            DDSPixelFormat PixelFormat;
            uint32_t Caps = 0;
            uint32_t Caps2 = 0;
            uint32_t Caps3 = 0;
            uint32_t Caps4 = 0;
            uint32_t Reserved2 = 0;
        };

        struct DDSHeaderDXT10 {
            uint32_t DXGIFormat = 0;
            uint32_t ResourceDimension = 3; // D3D10_RESOURCE_DIMENSION_TEXTURE2D
            uint32_t MiscFlag = 0;
            uint32_t ArraySize = 1;
            uint32_t MiscFlags2 = 1; // DDS_ALPHA_MODE_STRAIGHT
        };

        static_assert(sizeof(DDSPixelFormat) == 32, "DDSPixelFormat must be 32 bytes");
        static_assert(sizeof(DDSHeader) == 124, "DDSHeader must be 124 bytes");
        static_assert(sizeof(DDSHeaderDXT10) == 20, "DDSHeaderDXT10 must be 20 bytes");

        uint32_t ToDXGIFormat(ETextureCompressFormat fmt) {
            switch (fmt) {
                case ETextureCompressFormat::RGBA8_UNORM:      return kDXGI_FORMAT_R8G8B8A8_UNORM;
                case ETextureCompressFormat::RGBA8_UNORM_SRGB: return kDXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
                case ETextureCompressFormat::BC1_UNORM:        return kDXGI_FORMAT_BC1_UNORM;
                case ETextureCompressFormat::BC1_UNORM_SRGB:   return kDXGI_FORMAT_BC1_UNORM_SRGB;
                case ETextureCompressFormat::BC3_UNORM:        return kDXGI_FORMAT_BC3_UNORM;
                case ETextureCompressFormat::BC3_UNORM_SRGB:   return kDXGI_FORMAT_BC3_UNORM_SRGB;
                case ETextureCompressFormat::BC4_UNORM:        return kDXGI_FORMAT_BC4_UNORM;
                case ETextureCompressFormat::BC5_UNORM:        return kDXGI_FORMAT_BC5_UNORM;
                case ETextureCompressFormat::BC7_UNORM:        return kDXGI_FORMAT_BC7_UNORM;
                case ETextureCompressFormat::BC7_UNORM_SRGB:   return kDXGI_FORMAT_BC7_UNORM_SRGB;
                default: return 0;
            }
        }

        ETextureCompressFormat FromDXGIFormat(uint32_t dxgi) {
            switch (dxgi) {
                case kDXGI_FORMAT_R8G8B8A8_UNORM:      return ETextureCompressFormat::RGBA8_UNORM;
                case kDXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return ETextureCompressFormat::RGBA8_UNORM_SRGB;
                case kDXGI_FORMAT_BC1_UNORM:           return ETextureCompressFormat::BC1_UNORM;
                case kDXGI_FORMAT_BC1_UNORM_SRGB:      return ETextureCompressFormat::BC1_UNORM_SRGB;
                case kDXGI_FORMAT_BC3_UNORM:           return ETextureCompressFormat::BC3_UNORM;
                case kDXGI_FORMAT_BC3_UNORM_SRGB:      return ETextureCompressFormat::BC3_UNORM_SRGB;
                case kDXGI_FORMAT_BC4_UNORM:           return ETextureCompressFormat::BC4_UNORM;
                case kDXGI_FORMAT_BC5_UNORM:           return ETextureCompressFormat::BC5_UNORM;
                case kDXGI_FORMAT_BC7_UNORM:           return ETextureCompressFormat::BC7_UNORM;
                case kDXGI_FORMAT_BC7_UNORM_SRGB:      return ETextureCompressFormat::BC7_UNORM_SRGB;
                default: return ETextureCompressFormat::Unknown;
            }
        }

        // Pad-align dimensions up to multiple of 4 using edge clamping (D3D11/D3D12 require mip0 multiple of 4 for BCn)
        void AlignRGBAForBC(const uint8_t* src, uint32_t w, uint32_t h, std::vector<uint8_t>& out, uint32_t& outW, uint32_t& outH) {
            outW = (w + 3u) & ~3u;
            outH = (h + 3u) & ~3u;
            out.resize(static_cast<size_t>(outW) * outH * 4u);
            for (uint32_t y = 0; y < outH; ++y) {
                uint32_t sy = std::min(y, h - 1u);
                for (uint32_t x = 0; x < outW; ++x) {
                    uint32_t sx = std::min(x, w - 1u);
                    const uint8_t* s = src + (static_cast<size_t>(sy) * w + sx) * 4u;
                    uint8_t* d = out.data() + (static_cast<size_t>(y) * outW + x) * 4u;
                    d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3];
                }
            }
        }

        std::vector<uint8_t> DownsampleBox2x2(const uint8_t* src, uint32_t srcW, uint32_t srcH, uint32_t& dstW, uint32_t& dstH) {
            dstW = std::max(1u, srcW >> 1);
            dstH = std::max(1u, srcH >> 1);
            std::vector<uint8_t> dst(static_cast<size_t>(dstW) * dstH * 4u);
            for (uint32_t y = 0; y < dstH; ++y) {
                uint32_t y0 = std::min(y * 2u, srcH - 1u);
                uint32_t y1 = std::min(y * 2u + 1u, srcH - 1u);
                for (uint32_t x = 0; x < dstW; ++x) {
                    uint32_t x0 = std::min(x * 2u, srcW - 1u);
                    uint32_t x1 = std::min(x * 2u + 1u, srcW - 1u);
                    const uint8_t* p00 = src + (static_cast<size_t>(y0) * srcW + x0) * 4u;
                    const uint8_t* p10 = src + (static_cast<size_t>(y0) * srcW + x1) * 4u;
                    const uint8_t* p01 = src + (static_cast<size_t>(y1) * srcW + x0) * 4u;
                    const uint8_t* p11 = src + (static_cast<size_t>(y1) * srcW + x1) * 4u;
                    uint8_t* d = dst.data() + (static_cast<size_t>(y) * dstW + x) * 4u;
                    for (int c = 0; c < 4; ++c) {
                        d[c] = static_cast<uint8_t>((uint32_t(p00[c]) + p10[c] + p01[c] + p11[c] + 2u) >> 2);
                    }
                }
            }
            return dst;
        }

        void Gather4x4BlockRGBA(const uint8_t* rgba, uint32_t w, uint32_t h, uint32_t bx, uint32_t by, uint8_t outBlock[16][4]) {
            uint32_t px0 = bx * 4u;
            uint32_t py0 = by * 4u;
            for (uint32_t ty = 0; ty < 4; ++ty) {
                uint32_t sy = std::min(py0 + ty, h - 1u);
                for (uint32_t tx = 0; tx < 4; ++tx) {
                    uint32_t sx = std::min(px0 + tx, w - 1u);
                    const uint8_t* s = rgba + (static_cast<size_t>(sy) * w + sx) * 4u;
                    uint8_t* d = outBlock[ty * 4 + tx];
                    d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3];
                }
            }
        }

        // =====================================================================
        // BC4_UNORM (8 bytes / 4x4 block) - Also forms half of BC5_UNORM
        // =====================================================================
        void EncodeBC4Block(const uint8_t values[16], uint8_t out[8]) {
            uint8_t minV = 255, maxV = 0;
            for (int i = 0; i < 16; ++i) {
                if (values[i] < minV) minV = values[i];
                if (values[i] > maxV) maxV = values[i];
            }

            if (minV == maxV) {
                out[0] = maxV;
                out[1] = minV;
                std::memset(out + 2, 0, 6);
                return;
            }

            // 8-entry palette mode: ep0 > ep1
            out[0] = maxV;
            out[1] = minV;

            uint8_t palette[8];
            palette[0] = maxV;
            palette[1] = minV;
            for (int k = 1; k <= 6; ++k) {
                palette[k + 1] = static_cast<uint8_t>(((7 - k) * uint32_t(maxV) + k * uint32_t(minV) + 3u) / 7u);
            }

            uint64_t indexBits = 0;
            for (int i = 0; i < 16; ++i) {
                int bestIdx = 0;
                int bestErr = std::abs(int(values[i]) - int(palette[0]));
                for (int k = 1; k < 8; ++k) {
                    int err = std::abs(int(values[i]) - int(palette[k]));
                    if (err < bestErr) {
                        bestErr = err;
                        bestIdx = k;
                    }
                }
                indexBits |= (uint64_t(bestIdx & 7) << (3 * i));
            }

            for (int b = 0; b < 6; ++b) {
                out[2 + b] = static_cast<uint8_t>((indexBits >> (8 * b)) & 0xFFu);
            }
        }

        void DecodeBC4Block(const uint8_t in[8], uint8_t outValues[16]) {
            uint8_t ep0 = in[0];
            uint8_t ep1 = in[1];
            uint8_t palette[8];
            palette[0] = ep0;
            palette[1] = ep1;
            if (ep0 > ep1) {
                for (int k = 1; k <= 6; ++k) {
                    palette[k + 1] = static_cast<uint8_t>(((7 - k) * uint32_t(ep0) + k * uint32_t(ep1)) / 7u);
                }
            } else {
                for (int k = 1; k <= 4; ++k) {
                    palette[k + 1] = static_cast<uint8_t>(((5 - k) * uint32_t(ep0) + k * uint32_t(ep1)) / 5u);
                }
                palette[6] = 0u;
                palette[7] = 255u;
            }

            uint64_t indexBits = 0;
            for (int b = 0; b < 6; ++b) {
                indexBits |= (uint64_t(in[2 + b]) << (8 * b));
            }
            for (int i = 0; i < 16; ++i) {
                uint32_t idx = static_cast<uint32_t>((indexBits >> (3 * i)) & 0x7u);
                outValues[i] = palette[idx];
            }
        }

        void EncodeBC5Block(const uint8_t block[16][4], uint8_t out[16]) {
            uint8_t chR[16], chG[16];
            for (int i = 0; i < 16; ++i) {
                chR[i] = block[i][0];
                chG[i] = block[i][1];
            }
            EncodeBC4Block(chR, out);
            EncodeBC4Block(chG, out + 8);
        }

        void DecodeBC5Block(const uint8_t in[16], uint8_t outBlock[16][4]) {
            uint8_t chR[16], chG[16];
            DecodeBC4Block(in, chR);
            DecodeBC4Block(in + 8, chG);
            for (int i = 0; i < 16; ++i) {
                float nx = (float(chR[i]) / 255.0f) * 2.0f - 1.0f;
                float ny = (float(chG[i]) / 255.0f) * 2.0f - 1.0f;
                float nz = std::sqrt(std::max(0.0f, 1.0f - nx * nx - ny * ny));
                outBlock[i][0] = chR[i];
                outBlock[i][1] = chG[i];
                outBlock[i][2] = static_cast<uint8_t>(std::clamp((nz * 0.5f + 0.5f) * 255.0f + 0.5f, 0.0f, 255.0f));
                outBlock[i][3] = 255;
            }
        }

        // =====================================================================
        // BC7 Mode 6 Encoder & Decoder (16 bytes / 4x4 block)
        // Mode 6: 7-bit mode prefix (0x40), two 7.7.7.7 RGBA endpoints + 2 P-bits
        // (effective full 8-bit endpoints), 16 x 4-bit interpolation indices
        // (anchor index 0 is 3 bits with MSB=0).
        // =====================================================================
        constexpr int kBC7Weights4[16] = {
            0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64
        };

        struct BitWriter128 {
            uint64_t Lo = 0;
            uint64_t Hi = 0;
            uint32_t Pos = 0;

            void Write(uint32_t value, uint32_t bits) {
                uint64_t v = static_cast<uint64_t>(value) & ((bits >= 32) ? 0xFFFFFFFFULL : ((1ULL << bits) - 1ULL));
                if (Pos < 64) {
                    Lo |= (v << Pos);
                    if (Pos + bits > 64) {
                        Hi |= (v >> (64 - Pos));
                    }
                } else {
                    Hi |= (v << (Pos - 64));
                }
                Pos += bits;
            }

            void Flush(uint8_t out[16]) const {
                std::memcpy(out, &Lo, 8);
                std::memcpy(out + 8, &Hi, 8);
            }
        };

        struct BitReader128 {
            uint64_t Lo = 0;
            uint64_t Hi = 0;
            uint32_t Pos = 0;

            explicit BitReader128(const uint8_t in[16]) {
                std::memcpy(&Lo, in, 8);
                std::memcpy(&Hi, in + 8, 8);
            }

            uint32_t Read(uint32_t bits) {
                uint64_t val = 0;
                if (Pos < 64) {
                    val = Lo >> Pos;
                    if (Pos + bits > 64) {
                        val |= (Hi << (64 - Pos));
                    }
                } else {
                    val = Hi >> (Pos - 64);
                }
                Pos += bits;
                uint64_t mask = (bits >= 32) ? 0xFFFFFFFFULL : ((1ULL << bits) - 1ULL);
                return static_cast<uint32_t>(val & mask);
            }
        };

        inline uint8_t Quantize7WithPBit(int val, int pBit) {
            int clamped = std::clamp(val, 0, 255);
            int q = std::clamp((clamped - pBit + 1) >> 1, 0, 127);
            return static_cast<uint8_t>(q);
        }

        void EncodeBC7Mode6Block(const uint8_t block[16][4], uint8_t out[16]) {
            float mean[4] = { 0, 0, 0, 0 };
            for (int i = 0; i < 16; ++i) {
                for (int c = 0; c < 4; ++c) mean[c] += float(block[i][c]);
            }
            for (int c = 0; c < 4; ++c) mean[c] *= (1.0f / 16.0f);

            // Compute dominant axis via covariance power iteration in 4D RGBA
            float cov[4][4]{};
            for (int i = 0; i < 16; ++i) {
                float d[4] = {
                    float(block[i][0]) - mean[0],
                    float(block[i][1]) - mean[1],
                    float(block[i][2]) - mean[2],
                    float(block[i][3]) - mean[3]
                };
                for (int r = 0; r < 4; ++r)
                    for (int c = 0; c < 4; ++c)
                        cov[r][c] += d[r] * d[c];
            }

            float axis[4] = { 1.0f, 1.0f, 1.0f, 0.25f };
            for (int iter = 0; iter < 6; ++iter) {
                float next[4] = { 0, 0, 0, 0 };
                for (int r = 0; r < 4; ++r)
                    for (int c = 0; c < 4; ++c)
                        next[r] += cov[r][c] * axis[c];
                float lenSq = next[0] * next[0] + next[1] * next[1] + next[2] * next[2] + next[3] * next[3];
                if (lenSq < 1e-6f) break;
                float invLen = 1.0f / std::sqrt(lenSq);
                for (int c = 0; c < 4; ++c) axis[c] = next[c] * invLen;
            }

            float minT = 1e9f, maxT = -1e9f;
            int minIdx = 0, maxIdx = 0;
            for (int i = 0; i < 16; ++i) {
                float t = (float(block[i][0]) - mean[0]) * axis[0] +
                          (float(block[i][1]) - mean[1]) * axis[1] +
                          (float(block[i][2]) - mean[2]) * axis[2] +
                          (float(block[i][3]) - mean[3]) * axis[3];
                if (t < minT) { minT = t; minIdx = i; }
                if (t > maxT) { maxT = t; maxIdx = i; }
            }

            int rawE0[4], rawE1[4];
            for (int c = 0; c < 4; ++c) {
                rawE0[c] = block[minIdx][c];
                rawE1[c] = block[maxIdx][c];
            }

            // Choose P-bits directly from average endpoint LSB parity (fast O(1) vs 4x16x16 exhaustive)
            auto pickParityBit = [](const int raw[4]) -> int {
                int oddVotes = 0;
                for (int c = 0; c < 4; ++c) oddVotes += (raw[c] & 1);
                return (oddVotes >= 2) ? 1 : 0;
            };
            int bestP0 = pickParityBit(rawE0);
            int bestP1 = pickParityBit(rawE1);
            uint8_t bestQ0[4]{}, bestQ1[4]{};
            int ep0[4], ep1[4];
            for (int c = 0; c < 4; ++c) {
                bestQ0[c] = Quantize7WithPBit(rawE0[c], bestP0);
                bestQ1[c] = Quantize7WithPBit(rawE1[c], bestP1);
                ep0[c] = (bestQ0[c] << 1) | bestP0;
                ep1[c] = (bestQ1[c] << 1) | bestP1;
            }

            // Project along endpoint vector for O(1) initial weight estimate, then refine within +/-1
            float dir[4];
            float dirLenSq = 0.0f;
            for (int c = 0; c < 4; ++c) {
                dir[c] = float(ep1[c] - ep0[c]);
                dirLenSq += dir[c] * dir[c];
            }
            const float invDirLenSq = (dirLenSq > 1e-4f) ? (1.0f / dirLenSq) : 0.0f;

            uint8_t indices[16]{};
            for (int i = 0; i < 16; ++i) {
                int approxW = 0;
                if (invDirLenSq > 0.0f) {
                    float proj = ((float(block[i][0] - ep0[0]) * dir[0]) +
                                  (float(block[i][1] - ep0[1]) * dir[1]) +
                                  (float(block[i][2] - ep0[2]) * dir[2]) +
                                  (float(block[i][3] - ep0[3]) * dir[3])) * invDirLenSq;
                    approxW = std::clamp(static_cast<int>(proj * 15.0f + 0.5f), 0, 15);
                }

                int wMin = std::max(0, approxW - 1);
                int wMax = std::min(15, approxW + 1);
                int bestW = approxW;
                int64_t bestPixErr = INT64_MAX;
                for (int w = wMin; w <= wMax; ++w) {
                    int wt = kBC7Weights4[w];
                    int64_t pixErr = 0;
                    for (int c = 0; c < 4; ++c) {
                        int interp = ((64 - wt) * ep0[c] + wt * ep1[c] + 32) >> 6;
                        int diff = int(block[i][c]) - interp;
                        pixErr += int64_t(diff) * diff;
                    }
                    if (pixErr < bestPixErr) {
                        bestPixErr = pixErr;
                        bestW = w;
                    }
                }
                indices[i] = static_cast<uint8_t>(bestW);
            }

            // Enforce BC7 Mode 6 anchor constraint: texel 0 MSB must be 0 (indices[0] <= 7)
            if (indices[0] >= 8) {
                for (int c = 0; c < 4; ++c) std::swap(bestQ0[c], bestQ1[c]);
                std::swap(bestP0, bestP1);
                for (int i = 0; i < 16; ++i) {
                    indices[i] = static_cast<uint8_t>(15 - indices[i]);
                }
            }

            BitWriter128 bw;
            bw.Write(0x40u, 7); // Mode 6 bit = bit 6 set -> value 0b1000000
            for (int c = 0; c < 4; ++c) {
                bw.Write(bestQ0[c], 7);
                bw.Write(bestQ1[c], 7);
            }
            bw.Write(static_cast<uint32_t>(bestP0), 1);
            bw.Write(static_cast<uint32_t>(bestP1), 1);
            bw.Write(indices[0] & 0x7u, 3);
            for (int i = 1; i < 16; ++i) {
                bw.Write(indices[i] & 0xFu, 4);
            }
            bw.Flush(out);
        }

        void DecodeBC7Block(const uint8_t in[16], uint8_t outBlock[16][4]) {
            // Inspect leading zero count in byte 0 to determine BC7 mode
            uint8_t m = in[0];
            if (m == 0x40u) {
                // Fast exact Mode 6 decode
                BitReader128 br(in);
                (void)br.Read(7);
                int q0[4], q1[4];
                for (int c = 0; c < 4; ++c) {
                    q0[c] = static_cast<int>(br.Read(7));
                    q1[c] = static_cast<int>(br.Read(7));
                }
                int p0 = static_cast<int>(br.Read(1));
                int p1 = static_cast<int>(br.Read(1));
                int ep0[4], ep1[4];
                for (int c = 0; c < 4; ++c) {
                    ep0[c] = (q0[c] << 1) | p0;
                    ep1[c] = (q1[c] << 1) | p1;
                }
                for (int i = 0; i < 16; ++i) {
                    uint32_t idx = (i == 0) ? br.Read(3) : br.Read(4);
                    int wt = kBC7Weights4[idx];
                    for (int c = 0; c < 4; ++c) {
                        outBlock[i][c] = static_cast<uint8_t>(std::clamp(((64 - wt) * ep0[c] + wt * ep1[c] + 32) >> 6, 0, 255));
                    }
                }
                return;
            }

            // Fallback neutral grey for unimplemented external BC7 modes (modes 0..5, 7)
            for (int i = 0; i < 16; ++i) {
                outBlock[i][0] = 128; outBlock[i][1] = 128; outBlock[i][2] = 128; outBlock[i][3] = 255;
            }
        }

        // Minimal BC1 (DXT1) & BC3 (DXT5) decoders for legacy DDS thumbnail compatibility
        void DecodeRGB565(uint16_t c, uint8_t& r, uint8_t& g, uint8_t& b) {
            uint8_t r5 = static_cast<uint8_t>((c >> 11) & 0x1Fu);
            uint8_t g6 = static_cast<uint8_t>((c >> 5) & 0x3Fu);
            uint8_t b5 = static_cast<uint8_t>(c & 0x1Fu);
            r = static_cast<uint8_t>((r5 << 3) | (r5 >> 2));
            g = static_cast<uint8_t>((g6 << 2) | (g6 >> 4));
            b = static_cast<uint8_t>((b5 << 3) | (b5 >> 2));
        }

        void DecodeBC1Block(const uint8_t in[8], uint8_t outBlock[16][4], bool transparentZero = true) {
            uint16_t c0 = uint16_t(in[0]) | (uint16_t(in[1]) << 8);
            uint16_t c1 = uint16_t(in[2]) | (uint16_t(in[3]) << 8);
            uint8_t pal[4][4]{};
            DecodeRGB565(c0, pal[0][0], pal[0][1], pal[0][2]); pal[0][3] = 255;
            DecodeRGB565(c1, pal[1][0], pal[1][1], pal[1][2]); pal[1][3] = 255;
            if (c0 > c1 || !transparentZero) {
                for (int k = 0; k < 3; ++k) {
                    pal[2][k] = static_cast<uint8_t>((2 * pal[0][k] + pal[1][k]) / 3);
                    pal[3][k] = static_cast<uint8_t>((pal[0][k] + 2 * pal[1][k]) / 3);
                }
                pal[2][3] = 255; pal[3][3] = 255;
            } else {
                for (int k = 0; k < 3; ++k) {
                    pal[2][k] = static_cast<uint8_t>((pal[0][k] + pal[1][k]) / 2);
                    pal[3][k] = 0;
                }
                pal[2][3] = 255; pal[3][3] = 0;
            }
            uint32_t bits = uint32_t(in[4]) | (uint32_t(in[5]) << 8) | (uint32_t(in[6]) << 16) | (uint32_t(in[7]) << 24);
            for (int i = 0; i < 16; ++i) {
                uint32_t idx = (bits >> (2 * i)) & 3u;
                std::memcpy(outBlock[i], pal[idx], 4);
            }
        }

        void DecodeBC3Block(const uint8_t in[16], uint8_t outBlock[16][4]) {
            uint8_t alphas[16];
            DecodeBC4Block(in, alphas);
            DecodeBC1Block(in + 8, outBlock, false);
            for (int i = 0; i < 16; ++i) {
                outBlock[i][3] = alphas[i];
            }
        }
    } // namespace

    uint32_t TextureCompression::GetBlockBytes(ETextureCompressFormat fmt) {
        switch (fmt) {
            case ETextureCompressFormat::BC1_UNORM:
            case ETextureCompressFormat::BC1_UNORM_SRGB:
            case ETextureCompressFormat::BC4_UNORM:
                return 8u;
            case ETextureCompressFormat::BC3_UNORM:
            case ETextureCompressFormat::BC3_UNORM_SRGB:
            case ETextureCompressFormat::BC5_UNORM:
            case ETextureCompressFormat::BC7_UNORM:
            case ETextureCompressFormat::BC7_UNORM_SRGB:
                return 16u;
            case ETextureCompressFormat::RGBA8_UNORM:
            case ETextureCompressFormat::RGBA8_UNORM_SRGB:
                return 4u;
            default:
                return 0u;
        }
    }

    bool TextureCompression::IsBlockCompressed(ETextureCompressFormat fmt) {
        return fmt != ETextureCompressFormat::Unknown &&
               fmt != ETextureCompressFormat::RGBA8_UNORM &&
               fmt != ETextureCompressFormat::RGBA8_UNORM_SRGB;
    }

    const char* TextureCompression::FormatToString(ETextureCompressFormat fmt) {
        switch (fmt) {
            case ETextureCompressFormat::RGBA8_UNORM:      return "RGBA8_UNORM";
            case ETextureCompressFormat::RGBA8_UNORM_SRGB: return "RGBA8_UNORM_SRGB";
            case ETextureCompressFormat::BC1_UNORM:        return "BC1_UNORM";
            case ETextureCompressFormat::BC1_UNORM_SRGB:   return "BC1_UNORM_SRGB";
            case ETextureCompressFormat::BC3_UNORM:        return "BC3_UNORM";
            case ETextureCompressFormat::BC3_UNORM_SRGB:   return "BC3_UNORM_SRGB";
            case ETextureCompressFormat::BC4_UNORM:        return "BC4_UNORM";
            case ETextureCompressFormat::BC5_UNORM:        return "BC5_UNORM";
            case ETextureCompressFormat::BC7_UNORM:        return "BC7_UNORM";
            case ETextureCompressFormat::BC7_UNORM_SRGB:   return "BC7_UNORM_SRGB";
            default:                                       return "Unknown";
        }
    }

    bool TextureCompression::IsDDSBytes(const uint8_t* data, size_t size) {
        if (!data || size < 4) return false;
        uint32_t magic = 0;
        std::memcpy(&magic, data, 4);
        return magic == kDDSMagic;
    }

    bool TextureCompression::IsDDSFile(const std::string& path) {
        std::string low = path;
        std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (low.size() >= 4 && low.compare(low.size() - 4, 4, ".dds") == 0) {
            return true;
        }
        std::ifstream f(path, std::ios::binary);
        if (!f.is_open()) return false;
        uint8_t magic[4]{};
        f.read(reinterpret_cast<char*>(magic), 4);
        return f.gcount() == 4 && IsDDSBytes(magic, 4);
    }

    bool TextureCompression::CompressRGBAToDDSMemory(
        const uint8_t* rgbaPixels,
        uint32_t width,
        uint32_t height,
        ETextureCompressFormat targetFormat,
        bool generateMipmaps,
        std::vector<uint8_t>& outDDSBytes
    ) {
        if (!rgbaPixels || width == 0 || height == 0) return false;

        ETextureCompressFormat fmt = targetFormat;
        if (fmt != ETextureCompressFormat::BC7_UNORM &&
            fmt != ETextureCompressFormat::BC7_UNORM_SRGB &&
            fmt != ETextureCompressFormat::BC5_UNORM &&
            fmt != ETextureCompressFormat::BC4_UNORM &&
            fmt != ETextureCompressFormat::RGBA8_UNORM &&
            fmt != ETextureCompressFormat::RGBA8_UNORM_SRGB) {
            fmt = ETextureCompressFormat::BC7_UNORM;
        }

        const bool compressed = IsBlockCompressed(fmt);
        const uint32_t blockBytes = GetBlockBytes(fmt);

        // Align mip0 dimensions up to multiple of 4 when block-compressed so D3D11/D3D12/Vulkan validation passes cleanly
        std::vector<uint8_t> alignedMip0;
        uint32_t baseW = width, baseH = height;
        if (compressed && ((width & 3u) != 0 || (height & 3u) != 0)) {
            AlignRGBAForBC(rgbaPixels, width, height, alignedMip0, baseW, baseH);
        } else {
            alignedMip0.assign(rgbaPixels, rgbaPixels + static_cast<size_t>(width) * height * 4u);
        }

        // Build mip chain
        struct MipSource {
            uint32_t W = 0;
            uint32_t H = 0;
            std::vector<uint8_t> Pixels;
        };
        std::vector<MipSource> mipChain;
        mipChain.push_back({ baseW, baseH, std::move(alignedMip0) });
        if (generateMipmaps) {
            while (mipChain.back().W > 1 || mipChain.back().H > 1) {
                uint32_t nextW = 0, nextH = 0;
                auto nextPixels = DownsampleBox2x2(mipChain.back().Pixels.data(), mipChain.back().W, mipChain.back().H, nextW, nextH);
                mipChain.push_back({ nextW, nextH, std::move(nextPixels) });
            }
        }

        const uint32_t mipCount = static_cast<uint32_t>(mipChain.size());
        std::vector<uint8_t> payload;

        for (uint32_t m = 0; m < mipCount; ++m) {
            const uint32_t mw = mipChain[m].W;
            const uint32_t mh = mipChain[m].H;
            const uint8_t* src = mipChain[m].Pixels.data();

            if (!compressed) {
                payload.insert(payload.end(), src, src + static_cast<size_t>(mw) * mh * 4u);
                continue;
            }

            const uint32_t blocksW = std::max(1u, (mw + 3u) / 4u);
            const uint32_t blocksH = std::max(1u, (mh + 3u) / 4u);
            const size_t mipByteOffset = payload.size();
            payload.resize(mipByteOffset + static_cast<size_t>(blocksW) * blocksH * blockBytes);

            auto encodeRowRange = [&](uint32_t yBegin, uint32_t yEnd) {
                for (uint32_t by = yBegin; by < yEnd; ++by) {
                    for (uint32_t bx = 0; bx < blocksW; ++bx) {
                        uint8_t block[16][4];
                        Gather4x4BlockRGBA(src, mw, mh, bx, by, block);
                        uint8_t* dstBlock = payload.data() + mipByteOffset +
                            (static_cast<size_t>(by) * blocksW + bx) * blockBytes;

                        if (fmt == ETextureCompressFormat::BC4_UNORM) {
                            uint8_t ch[16];
                            for (int i = 0; i < 16; ++i) ch[i] = block[i][0];
                            EncodeBC4Block(ch, dstBlock);
                        } else if (fmt == ETextureCompressFormat::BC5_UNORM) {
                            EncodeBC5Block(block, dstBlock);
                        } else {
                            EncodeBC7Mode6Block(block, dstBlock);
                        }
                    }
                }
            };

            if (static_cast<uint64_t>(blocksW) * blocksH >= 4096u && blocksH >= 8u) {
                if (Service<TaskScheduler>::IsRegistered() && TaskScheduler::Get().IsRunning() && TaskScheduler::Get().GetActiveWorkerCount() > 0) {
                    const uint32_t workers = static_cast<uint32_t>(std::max<size_t>(1, TaskScheduler::Get().GetActiveWorkerCount() + 1));
                    const uint32_t batchRows = std::max(4u, (blocksH + workers - 1u) / workers);
                    TaskScheduler::Get().ParallelFor(blocksH, batchRows, [&](uint32_t startRow, uint32_t rowCount) {
                        encodeRowRange(startRow, startRow + rowCount);
                    });
                } else {
                    const uint32_t hwThreads = std::max(1u, std::thread::hardware_concurrency());
                    if (hwThreads > 1u) {
                        uint32_t numWorkers = std::min(hwThreads, blocksH);
                        std::vector<std::thread> workers;
                        workers.reserve(numWorkers);
                        uint32_t rowsPerWorker = (blocksH + numWorkers - 1u) / numWorkers;
                        for (uint32_t t = 0; t < numWorkers; ++t) {
                            uint32_t y0 = t * rowsPerWorker;
                            if (y0 >= blocksH) break;
                            uint32_t y1 = std::min(blocksH, y0 + rowsPerWorker);
                            workers.emplace_back([&, y0, y1]() { encodeRowRange(y0, y1); });
                        }
                        for (auto& wThread : workers) {
                            if (wThread.joinable()) wThread.join();
                        }
                    } else {
                        encodeRowRange(0u, blocksH);
                    }
                }
            } else {
                encodeRowRange(0u, blocksH);
            }
        }

        DDSHeader hdr{};
        hdr.Size = 124;
        hdr.Flags = kDDSD_CAPS | kDDSD_HEIGHT | kDDSD_WIDTH | kDDSD_PIXELFORMAT;
        if (mipCount > 1) hdr.Flags |= kDDSD_MIPMAPCOUNT;
        if (compressed) hdr.Flags |= kDDSD_LINEARSIZE;
        else hdr.Flags |= kDDSD_PITCH;

        hdr.Width = baseW;
        hdr.Height = baseH;
        hdr.Depth = 1;
        hdr.MipMapCount = mipCount;
        if (compressed) {
            uint32_t bw0 = std::max(1u, (baseW + 3u) / 4u);
            uint32_t bh0 = std::max(1u, (baseH + 3u) / 4u);
            hdr.PitchOrLinearSize = bw0 * bh0 * blockBytes;
        } else {
            hdr.PitchOrLinearSize = baseW * 4u;
        }

        hdr.PixelFormat.Size = 32;
        hdr.PixelFormat.Flags = kDDPF_FOURCC;
        hdr.PixelFormat.FourCC = kFourCC_DX10;

        hdr.Caps = kDDSCAPS_TEXTURE;
        if (mipCount > 1) {
            hdr.Caps |= kDDSCAPS_COMPLEX | kDDSCAPS_MIPMAP;
        }

        DDSHeaderDXT10 dx10{};
        dx10.DXGIFormat = ToDXGIFormat(fmt);
        dx10.ResourceDimension = 3u;
        dx10.ArraySize = 1u;
        dx10.MiscFlags2 = 1u;

        const size_t totalSize = 4u + sizeof(DDSHeader) + sizeof(DDSHeaderDXT10) + payload.size();
        outDDSBytes.resize(totalSize);
        uint8_t* p = outDDSBytes.data();
        std::memcpy(p, &kDDSMagic, 4u); p += 4u;
        std::memcpy(p, &hdr, sizeof(DDSHeader)); p += sizeof(DDSHeader);
        std::memcpy(p, &dx10, sizeof(DDSHeaderDXT10)); p += sizeof(DDSHeaderDXT10);
        std::memcpy(p, payload.data(), payload.size());
        return true;
    }

    bool TextureCompression::CompressImageFileToDDS(
        const std::string& sourceImagePath,
        const std::string& outputDDSPath,
        ETextureCompressFormat targetFormat,
        bool generateMipmaps
    ) {
        std::error_code ec;
        if (!std::filesystem::exists(sourceImagePath, ec)) return false;

        int w = 0, h = 0, channels = 0;
        stbi_uc* pixels = stbi_load(sourceImagePath.c_str(), &w, &h, &channels, 4);
        if (!pixels || w <= 0 || h <= 0) {
            if (pixels) stbi_image_free(pixels);
            return false;
        }

        std::vector<uint8_t> ddsBytes;
        bool ok = CompressRGBAToDDSMemory(
            pixels,
            static_cast<uint32_t>(w),
            static_cast<uint32_t>(h),
            targetFormat,
            generateMipmaps,
            ddsBytes
        );
        stbi_image_free(pixels);

        if (!ok || ddsBytes.empty()) return false;

        std::filesystem::path outP(outputDDSPath);
        if (outP.has_parent_path()) {
            std::filesystem::create_directories(outP.parent_path(), ec);
        }

        std::ofstream out(outputDDSPath, std::ios::binary);
        if (!out.is_open()) return false;
        out.write(reinterpret_cast<const char*>(ddsBytes.data()), static_cast<std::streamsize>(ddsBytes.size()));
        out.close();

        ENG_CORE_INFO("TextureCompression: Compressed '{}' ({}x{}) -> '{}' [{}] ({} KB)",
            sourceImagePath, w, h, outputDDSPath, FormatToString(targetFormat), ddsBytes.size() / 1024);
        return true;
    }

    bool TextureCompression::ParseDDSFromMemory(const uint8_t* bytes, size_t byteSize, DDSImageData& outImage) {
        outImage = {};
        if (!bytes || byteSize < 4u + sizeof(DDSHeader)) return false;

        uint32_t magic = 0;
        std::memcpy(&magic, bytes, 4u);
        if (magic != kDDSMagic) return false;

        DDSHeader hdr{};
        std::memcpy(&hdr, bytes + 4u, sizeof(DDSHeader));
        if (hdr.Size != 124u || hdr.Width == 0u || hdr.Height == 0u) return false;

        size_t offset = 4u + sizeof(DDSHeader);
        ETextureCompressFormat fmt = ETextureCompressFormat::Unknown;

        if ((hdr.PixelFormat.Flags & kDDPF_FOURCC) && hdr.PixelFormat.FourCC == kFourCC_DX10) {
            if (byteSize < offset + sizeof(DDSHeaderDXT10)) return false;
            DDSHeaderDXT10 dx10{};
            std::memcpy(&dx10, bytes + offset, sizeof(DDSHeaderDXT10));
            offset += sizeof(DDSHeaderDXT10);
            fmt = FromDXGIFormat(dx10.DXGIFormat);
        } else if (hdr.PixelFormat.Flags & kDDPF_FOURCC) {
            switch (hdr.PixelFormat.FourCC) {
                case kFourCC_DXT1: fmt = ETextureCompressFormat::BC1_UNORM; break;
                case kFourCC_DXT5: fmt = ETextureCompressFormat::BC3_UNORM; break;
                case kFourCC_ATI1:
                case kFourCC_BC4U: fmt = ETextureCompressFormat::BC4_UNORM; break;
                case kFourCC_ATI2:
                case kFourCC_BC5U: fmt = ETextureCompressFormat::BC5_UNORM; break;
                default: fmt = ETextureCompressFormat::Unknown; break;
            }
        } else if ((hdr.PixelFormat.Flags & kDDPF_RGB) && hdr.PixelFormat.RGBBitCount == 32) {
            fmt = ETextureCompressFormat::RGBA8_UNORM;
        }

        if (fmt == ETextureCompressFormat::Unknown) return false;

        uint32_t mipCount = std::max(1u, hdr.MipMapCount);
        const uint32_t blockBytes = GetBlockBytes(fmt);
        const bool compressed = IsBlockCompressed(fmt);

        outImage.Width = hdr.Width;
        outImage.Height = hdr.Height;
        outImage.Format = fmt;
        outImage.IsSRGB = (fmt == ETextureCompressFormat::RGBA8_UNORM_SRGB ||
                           fmt == ETextureCompressFormat::BC1_UNORM_SRGB ||
                           fmt == ETextureCompressFormat::BC3_UNORM_SRGB ||
                           fmt == ETextureCompressFormat::BC7_UNORM_SRGB);

        uint32_t curW = hdr.Width;
        uint32_t curH = hdr.Height;
        uint32_t totalPayloadNeeded = 0;

        for (uint32_t m = 0; m < mipCount; ++m) {
            DDSMipLevel mip;
            mip.Width = curW;
            mip.Height = curH;
            if (compressed) {
                uint32_t bw = std::max(1u, (curW + 3u) / 4u);
                uint32_t bh = std::max(1u, (curH + 3u) / 4u);
                mip.RowPitch = bw * blockBytes;
                mip.SlicePitch = mip.RowPitch * bh;
            } else {
                mip.RowPitch = curW * 4u;
                mip.SlicePitch = mip.RowPitch * curH;
            }
            mip.DataOffset = totalPayloadNeeded;
            mip.DataSize = mip.SlicePitch;

            if (offset + static_cast<size_t>(totalPayloadNeeded) + mip.DataSize > byteSize) {
                // Clamp mip count if truncated by tool export
                break;
            }

            outImage.Mips.push_back(mip);
            totalPayloadNeeded += mip.DataSize;
            curW = std::max(1u, curW >> 1);
            curH = std::max(1u, curH >> 1);
        }

        if (outImage.Mips.empty() || totalPayloadNeeded == 0u) return false;
        outImage.MipCount = static_cast<uint32_t>(outImage.Mips.size());
        outImage.Payload.assign(bytes + offset, bytes + offset + totalPayloadNeeded);
        return true;
    }

    bool TextureCompression::ParseDDSFile(const std::string& path, DDSImageData& outImage) {
        std::error_code ec;
        std::vector<uint8_t> bytes;
        if (std::filesystem::exists(path, ec)) {
            std::ifstream f(path, std::ios::binary | std::ios::ate);
            if (!f.is_open()) return false;
            std::streamsize sz = f.tellg();
            if (sz <= 0) return false;
            f.seekg(0, std::ios::beg);
            bytes.resize(static_cast<size_t>(sz));
            f.read(reinterpret_cast<char*>(bytes.data()), sz);
        } else {
            bytes = VFS::ReadFile(path);
        }
        if (bytes.empty()) return false;
        return ParseDDSFromMemory(bytes.data(), bytes.size(), outImage);
    }

    bool TextureCompression::DecodeDDSToRGBA(const DDSImageData& dds, std::vector<uint8_t>& outRGBA, uint32_t& outWidth, uint32_t& outHeight) {
        if (!dds.IsValid()) return false;
        outWidth = dds.Width;
        outHeight = dds.Height;
        outRGBA.resize(static_cast<size_t>(outWidth) * outHeight * 4u);

        const DDSMipLevel& mip0 = dds.Mips[0];
        if (mip0.DataOffset + mip0.DataSize > dds.Payload.size()) return false;
        const uint8_t* src = dds.Payload.data() + mip0.DataOffset;

        if (!IsBlockCompressed(dds.Format)) {
            std::memcpy(outRGBA.data(), src, outRGBA.size());
            return true;
        }

        const uint32_t blockBytes = GetBlockBytes(dds.Format);
        const uint32_t bw = std::max(1u, (outWidth + 3u) / 4u);
        const uint32_t bh = std::max(1u, (outHeight + 3u) / 4u);

        for (uint32_t by = 0; by < bh; ++by) {
            for (uint32_t bx = 0; bx < bw; ++bx) {
                const uint8_t* blk = src + (static_cast<size_t>(by) * bw + bx) * blockBytes;
                uint8_t decoded[16][4]{};

                switch (dds.Format) {
                    case ETextureCompressFormat::BC4_UNORM: {
                        uint8_t ch[16]{};
                        DecodeBC4Block(blk, ch);
                        for (int i = 0; i < 16; ++i) {
                            decoded[i][0] = ch[i]; decoded[i][1] = ch[i]; decoded[i][2] = ch[i]; decoded[i][3] = 255;
                        }
                        break;
                    }
                    case ETextureCompressFormat::BC5_UNORM:
                        DecodeBC5Block(blk, decoded);
                        break;
                    case ETextureCompressFormat::BC7_UNORM:
                    case ETextureCompressFormat::BC7_UNORM_SRGB:
                        DecodeBC7Block(blk, decoded);
                        break;
                    case ETextureCompressFormat::BC1_UNORM:
                    case ETextureCompressFormat::BC1_UNORM_SRGB:
                        DecodeBC1Block(blk, decoded);
                        break;
                    case ETextureCompressFormat::BC3_UNORM:
                    case ETextureCompressFormat::BC3_UNORM_SRGB:
                        DecodeBC3Block(blk, decoded);
                        break;
                    default:
                        return false;
                }

                for (uint32_t ty = 0; ty < 4; ++ty) {
                    uint32_t py = by * 4u + ty;
                    if (py >= outHeight) continue;
                    for (uint32_t tx = 0; tx < 4; ++tx) {
                        uint32_t px = bx * 4u + tx;
                        if (px >= outWidth) continue;
                        uint8_t* dst = outRGBA.data() + (static_cast<size_t>(py) * outWidth + px) * 4u;
                        std::memcpy(dst, decoded[ty * 4 + tx], 4);
                    }
                }
            }
        }
        return true;
    }

    bool TextureCompression::LoadDDSAsRGBA(const std::string& path, std::vector<uint8_t>& outRGBA, uint32_t& outWidth, uint32_t& outHeight) {
        DDSImageData dds;
        if (!ParseDDSFile(path, dds)) return false;
        return DecodeDDSToRGBA(dds, outRGBA, outWidth, outHeight);
    }

}
