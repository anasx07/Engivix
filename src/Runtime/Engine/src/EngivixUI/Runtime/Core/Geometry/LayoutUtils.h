#pragma once

#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include <vector>
#include <span>
#include <algorithm>
#include <glm/glm.hpp>
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"

namespace Engivix::UI {
namespace LayoutUtils {

    struct FLayoutItemInput {
        int Index;
        float FlexGrow;
        float FlexShrink;
        float Basis; // Initial main-axis size (from flex-basis or desired size)
        float AspectRatio = 0.0f; // Aspect ratio to maintain (0 = ignore)
        glm::vec2 DesiredSize{0,0}; // Full 2D desired size for cross-axis alignment
        float MinSize = 0.0f;
        float MaxSize = FLT_MAX;
        FMargin Padding;
        int AlignMain = 3; // Default to Fill
        int AlignCross = 3; // Default to Fill
    };

    struct FLayoutGeometry {
        float x, y, width, height;
    };

    struct FLayoutItemResult {
        int Index;
        FLayoutGeometry Frame; // Final child geometry relative to parent
    };

    // Centralized Alignment Math
    inline FLayoutGeometry calculateAlignedBox(
        const FLayoutGeometry& allocatedSlot,
        const glm::vec2& childDesiredSize,
        const FMargin& padding,
        HAlign hAlign,
        VAlign vAlign,
        float aspectRatio = 0.0f) 
    {
        // 1. Apply Padding to get Content Area
        float contentX = allocatedSlot.x + padding.Left;
        float contentY = allocatedSlot.y + padding.Top;
        float contentW = std::max(0.0f, allocatedSlot.width - padding.Left - padding.Right);
        float contentH = std::max(0.0f, allocatedSlot.height - padding.Top - padding.Bottom);

        float finalW = childDesiredSize.x;
        float finalH = childDesiredSize.y;

        // 2. Aspect Ratio Fitting
        if (aspectRatio > 0.001f) {
            // Priority 1: Fill the slot while maintaining ratio
            if (hAlign == HAlign::Fill && vAlign == VAlign::Fill) {
                float slotRatio = contentW / contentH;
                if (slotRatio > aspectRatio) {
                    finalH = contentH;
                    finalW = contentH * aspectRatio;
                } else {
                    finalW = contentW;
                    finalH = contentW / aspectRatio;
                }
            } else if (hAlign == HAlign::Fill) {
                finalW = contentW;
                finalH = contentW / aspectRatio;
            } else if (vAlign == VAlign::Fill) {
                finalH = contentH;
                finalW = contentH * aspectRatio;
            } else {
                // Not filling, just respect the ratio for the desired size
                // (Already handled by childDesiredSize if calculated correctly, 
                // but we enforce it here for safety)
                finalW = std::min(childDesiredSize.x, contentW);
                finalH = finalW / aspectRatio;
                if (finalH > contentH) {
                    finalH = contentH;
                    finalW = contentH * aspectRatio;
                }
            }
        } else {
            // 3. Standard Alignment sizing
            if (hAlign == HAlign::Fill) finalW = contentW;
            else finalW = std::min(finalW, contentW);

            if (vAlign == VAlign::Fill) finalH = contentH;
            else finalH = std::min(finalH, contentH);
        }

        float finalX = contentX;
        float finalY = contentY;

        // 4. Position within Content Area based on Alignment
        switch (hAlign) {
            case HAlign::Left:   break;
            case HAlign::Center: finalX += (contentW - finalW) * 0.5f; break;
            case HAlign::Right:  finalX += (contentW - finalW); break;
            case HAlign::Fill:   finalX += (contentW - finalW) * 0.5f; break; // Center within leftover if Fill + AR
        }

        switch (vAlign) {
            case VAlign::Top:    break;
            case VAlign::Center: finalY += (contentH - finalH) * 0.5f; break;
            case VAlign::Bottom: finalY += (contentH - finalH); break;
            case VAlign::Fill:   finalY += (contentH - finalH) * 0.5f; break;
        }

        return {finalX, finalY, finalW, finalH};
    }

    // Solves a linear stack layout (Row or Column)
    inline std::vector<FLayoutItemResult> solveStackLayout(
        std::span<const FLayoutItemInput> inputs,
        const Geometry& parentGeo,
        float spacing,
        bool isHorizontal)
    {
        if (inputs.empty()) return {};

        // Use safe access pattern - return empty if render geometry not valid
        const auto* render = parentGeo.tryGetRender();
        if (!render) {
            // Parent geometry not yet valid for layout - return empty results
            return {};
        }

        std::vector<FLayoutItemResult> results;
        results.reserve(inputs.size());

        float totalSpace = isHorizontal ? render->size.x : render->size.y;
        float startMain = isHorizontal ? render->absolutePosition.x : render->absolutePosition.y;
        float startCross = isHorizontal ? render->absolutePosition.y : render->absolutePosition.x;
        float sizeCross = isHorizontal ? render->size.y : render->size.x;

        // 1. Calculate Basis and Total Used Space
        float totalBasis = 0.0f;
        int visibleCount = (int)inputs.size(); 
        
        struct MutableItem {
            float currentSize;
            float basis;
            const FLayoutItemInput* input;
        };
        std::vector<MutableItem> workingItems;
        workingItems.reserve(inputs.size());

        for (const auto& in : inputs) {
            float size = in.Basis; // Desired size (no padding included in Basis usually, but user passed desired)
            // SBoxPanel passes desired size. Padding is handled during alignment.
            // Wait, standard flexbox 'basis' includes padding if box-sizing is border-box.
            // Here we treat Basis as "Desired Content Size + Padding" for layout calculation purposes?
            // The input.Basis from SBoxPanel is just desired size.
            // We need to account for padding impacting the *minimum* slot size?
            // Let's assume Basis is "Space required by child in main axis".
            // So we should ADD padding to basis if the basis is content-box?
            // SBoxPanel passes `des.x` or `des.y`.
            // Let's add padding to basis for the layout algorithm to ensure we reserve enough space.
            float padMain = isHorizontal ? in.Padding.horizontal() : in.Padding.vertical();
            size += padMain;

            if (in.MinSize > 0) size = std::max(size, in.MinSize);
            if (in.MaxSize > 0) size = std::min(size, in.MaxSize);

            workingItems.push_back({size, size, &in}); // current, original basis
            totalBasis += size;
        }

        float totalSpacing = spacing * std::max(0, visibleCount - 1);
        float availableForContent = totalSpace - totalSpacing;
        float freeSpace = availableForContent - totalBasis;

        // Trace logging for layout debugging
        if (totalSpace > 0) {
            // Engivix::UI::UILogger::trace("StackLayout: Space={}, Content={}, TotalBasis={}, Free={}", totalSpace, availableForContent, totalBasis, freeSpace);
        }

        // 2. Distribute Free Space
        if (freeSpace > 0) {
            float totalGrow = 0;
            for (const auto& in : inputs) totalGrow += in.FlexGrow;

            if (totalGrow > 0) {
                for (auto& item : workingItems) {
                    if (item.input->FlexGrow > 0) {
                        float extra = freeSpace * (item.input->FlexGrow / totalGrow);
                        item.currentSize += extra;
                    }
                }
            }
        } else if (freeSpace < 0) {
             float totalShrinkScaled = 0;
             for (const auto& item : workingItems) {
                 totalShrinkScaled += item.input->FlexShrink * item.basis; 
             }

             if (totalShrinkScaled > 0) {
                 float shrinkAmount = -freeSpace;
                 for (auto& item : workingItems) {
                      float scaled = item.input->FlexShrink * item.basis;
                      float reduction = shrinkAmount * (scaled / totalShrinkScaled);
                      item.currentSize = std::max(0.0f, item.currentSize - reduction);
                 }
             }
        }

        // 3. Final Constraint Check & Geometry Generation
        float currentPos = startMain;

        for (int i = 0; i < (int)workingItems.size(); ++i) {
            auto& item = workingItems[i];
            const auto& in = inputs[i];

            if (in.MinSize > 0) item.currentSize = std::max(item.currentSize, in.MinSize);
            if (in.MaxSize > 0) item.currentSize = std::min(item.currentSize, in.MaxSize);

            // Handle Aspect Ratio: If aspect ratio is specified, the cross-axis size should be locked 
            // relative to the main axis currentSize (after flexing).
            // Actually, solveStackLayout returns SLOT frames. 
            // Alignment math (calculateAlignedBox) handles fitting the widget inside the slot.

            FLayoutGeometry slotGeo;
            if (isHorizontal) {
                slotGeo = {currentPos, startCross, item.currentSize, sizeCross};
            } else {
                slotGeo = {startCross, currentPos, sizeCross, item.currentSize};
            }
            
            FLayoutItemResult res;
            res.Index = in.Index;
            
            // Map solver's generic alignment back to HAlign/VAlign based on orientation
            HAlign hAlign = isHorizontal ? (HAlign)in.AlignMain : (HAlign)in.AlignCross;
            VAlign vAlign = isHorizontal ? (VAlign)in.AlignCross : (VAlign)in.AlignMain;
            
            // USE ENHANCED ALIGNMENT (including Aspect Ratio support in calculateAlignedBox)
            res.Frame = calculateAlignedBox(slotGeo, in.DesiredSize, in.Padding, hAlign, vAlign, in.AspectRatio);
            
            results.push_back(res);
            currentPos += item.currentSize + spacing;
        }

        return results;
    }

    struct FOverlayItemInput {
        int Index;
        glm::vec2 DesiredSize;
        FMargin Padding;
        HAlign HAlignment;
        VAlign VAlignment;
    };

    inline std::vector<FLayoutItemResult> solveOverlayLayout(
        std::span<const FOverlayItemInput> inputs,
        const Geometry& parentGeo)
    {
        // Use safe access pattern - return empty if render geometry not valid
        const auto* render = parentGeo.tryGetRender();
        if (!render) {
            return {};
        }

        std::vector<FLayoutItemResult> results;
        results.reserve(inputs.size());

        FLayoutGeometry parentRect = {
            render->absolutePosition.x, render->absolutePosition.y,
            render->size.x, render->size.y
        };

        for (const auto& in : inputs) {
            FLayoutItemResult res;
            res.Index = in.Index;
            res.Frame = calculateAlignedBox(parentRect, in.DesiredSize, in.Padding, in.HAlignment, in.VAlignment);
            results.push_back(res);
        }
        return results;
    }

    struct FCanvasItemInput {
        int Index;
        glm::vec2 Position; // Relative offset
        glm::vec2 Size;     // Explicit size (if 0, use Desired)
        glm::vec2 DesiredSize;
    };

    inline std::vector<FLayoutItemResult> solveCanvasLayout(
        std::span<const FCanvasItemInput> inputs,
        const Geometry& parentGeo)
    {
        // Use safe access pattern - return empty if render geometry not valid
        const auto* render = parentGeo.tryGetRender();
        if (!render) {
            return {};
        }

        std::vector<FLayoutItemResult> results;
        results.reserve(inputs.size());

        for (const auto& in : inputs) {
            FLayoutItemResult res;
            res.Index = in.Index;

            float w = in.Size.x > 0 ? in.Size.x : in.DesiredSize.x;
            float h = in.Size.y > 0 ? in.Size.y : in.DesiredSize.y;

            res.Frame = {
                render->absolutePosition.x + in.Position.x,
                render->absolutePosition.y + in.Position.y,
                w, h
            };
            results.push_back(res);
        }
        return results;
    }

} // namespace LayoutUtils
} // namespace Engivix::UI




