#include "Gizmo.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Renderer/RenderCommand.h"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/intersect.hpp>

namespace Engivix::UI {

    bool RayAABBIntersect(const glm::vec3& rayOrigin, const glm::vec3& rayDir, const glm::vec3& min, const glm::vec3& max, float& t) {
        float tmin = 0.0f;
        float tmax = 1e9f;

        for (int i = 0; i < 3; ++i) {
            if (std::abs(rayDir[i]) < 1e-7f) {
                // Ray is parallel to the slab. Check if origin is outside slab bounds.
                if (rayOrigin[i] < min[i] || rayOrigin[i] > max[i]) {
                    return false;
                }
            } else {
                float invD = 1.0f / rayDir[i];
                float t1 = (min[i] - rayOrigin[i]) * invD;
                float t2 = (max[i] - rayOrigin[i]) * invD;
                if (t1 > t2) std::swap(t1, t2);
                tmin = std::max(tmin, t1);
                tmax = std::min(tmax, t2);
                if (tmin > tmax) return false;
            }
        }

        if (tmax < 0.0f) return false;
        t = tmin;
        return true;
    }

    bool Gizmo::HitTest(const glm::vec3& rayOrigin, const glm::vec3& rayDir, const Engivix::TransformComponent& transform, GizmoMode mode, GizmoType& outType, bool isWorldSpace) {
        float closestT = 1e9f;
        outType = GizmoType::None;

        glm::mat4 rotation = glm::mat4(1.0f);
        if (!isWorldSpace) {
            rotation = glm::rotate(glm::mat4(1.0f), transform.Rotation.z, glm::vec3(0,0,1))
                     * glm::rotate(glm::mat4(1.0f), transform.Rotation.y, glm::vec3(0,1,0))
                     * glm::rotate(glm::mat4(1.0f), transform.Rotation.x, glm::vec3(1,0,0));
        }
        glm::vec3 origin = transform.Translation;

        // Transform the pick ray into the local coordinate frame of the gizmo
        glm::mat4 transformMatrix = glm::translate(glm::mat4(1.0f), origin) * rotation;
        glm::mat4 invTransform = glm::inverse(transformMatrix);

        glm::vec3 localRayOrigin = glm::vec3(invTransform * glm::vec4(rayOrigin, 1.0f));
        glm::vec3 localRayDir = glm::normalize(glm::vec3(invTransform * glm::vec4(rayDir, 0.0f)));

        float distance = glm::distance(rayOrigin, transform.Translation);
        float scaleFactor = std::max(0.05f, distance * 0.12f);

        auto checkAxis = [&](const glm::vec3& offset, const glm::vec3& size, GizmoType type) {
            float t;
            glm::vec3 scaledOffset = offset * scaleFactor;
            glm::vec3 scaledSize = size * scaleFactor;
            glm::vec3 min = scaledOffset - scaledSize * 0.5f;
            glm::vec3 max = scaledOffset + scaledSize * 0.5f;
            if (RayAABBIntersect(localRayOrigin, localRayDir, min, max, t)) {
                if (t < closestT) {
                    closestT = t;
                    outType = type;
                }
            }
        };

        auto checkLinearAxis = [&](const glm::vec3& dir, GizmoType type, float maxReach = 0.95f) {
            const int steps = 7;
            for (int i = 1; i <= steps; ++i) {
                float d = (float)i * (maxReach / (float)steps);
                checkAxis(dir * d, { 0.16f, 0.16f, 0.16f }, type);
            }
        };

        if (mode == GizmoMode::Translate) {
            // Check planes first
            checkAxis({ 0.22f, 0.22f, 0.0f }, { 0.18f, 0.18f, 0.06f }, GizmoType::TranslateXY);
            checkAxis({ 0.0f, 0.22f, 0.22f }, { 0.06f, 0.18f, 0.18f }, GizmoType::TranslateYZ);
            checkAxis({ 0.22f, 0.0f, 0.22f }, { 0.18f, 0.06f, 0.18f }, GizmoType::TranslateXZ);

            // Axes shafts and arrowhead cones
            checkLinearAxis({ 1.0f, 0.0f, 0.0f }, GizmoType::TranslateX, 0.95f);
            checkLinearAxis({ 0.0f, 1.0f, 0.0f }, GizmoType::TranslateY, 0.95f);
            checkLinearAxis({ 0.0f, 0.0f, 1.0f }, GizmoType::TranslateZ, 0.95f);
        } else if (mode == GizmoMode::Scale) {
            checkAxis({ 0.0f, 0.0f, 0.0f }, { 0.22f, 0.22f, 0.22f }, GizmoType::ScaleGlobal);
            checkLinearAxis({ 1.0f, 0.0f, 0.0f }, GizmoType::ScaleX, 0.88f);
            checkLinearAxis({ 0.0f, 1.0f, 0.0f }, GizmoType::ScaleY, 0.88f);
            checkLinearAxis({ 0.0f, 0.0f, 1.0f }, GizmoType::ScaleZ, 0.88f);
        } else if (mode == GizmoMode::Rotate) {
            const int hitPoints = 32;
            float radius = 0.75f;
            for (int i = 0; i < hitPoints; ++i) {
                float angle = (float)i * (2.0f * 3.14159265f) / (float)hitPoints;
                checkAxis({ 0.0f, radius * std::cos(angle), radius * std::sin(angle) }, { 0.18f, 0.18f, 0.18f }, GizmoType::RotateX);
                checkAxis({ radius * std::cos(angle), 0.0f, radius * std::sin(angle) }, { 0.18f, 0.18f, 0.18f }, GizmoType::RotateY);
                checkAxis({ radius * std::cos(angle), radius * std::sin(angle), 0.0f }, { 0.18f, 0.18f, 0.18f }, GizmoType::RotateZ);
            }
        }

        return outType != GizmoType::None;
    }

    void Gizmo::Draw(const Engivix::TransformComponent& transform, GizmoMode mode, GizmoType hoveredType, bool isWorldSpace, float scaleFactor) {
        using namespace Engivix;

        glm::mat4 rotation = glm::mat4(1.0f);
        if (!isWorldSpace) {
            rotation = glm::rotate(glm::mat4(1.0f), transform.Rotation.z, glm::vec3(0,0,1))
                     * glm::rotate(glm::mat4(1.0f), transform.Rotation.y, glm::vec3(0,1,0))
                     * glm::rotate(glm::mat4(1.0f), transform.Rotation.x, glm::vec3(1,0,0));
        }
        glm::vec3 origin = transform.Translation;
        glm::mat4 gizmoMatrix = glm::translate(glm::mat4(1.0f), origin) * rotation;

        auto renderAllHandles = [&](bool isOccludedPass) {
            auto getMaterial = [&](GizmoType type, const glm::vec4& color, bool isPlane = false) {
                Material mat;
                mat.SetScalar("Unlit", 1.0f);   // always render fully bright, ignore scene lighting
                mat.SetTexture("AlbedoMap", 0);
                mat.TwoSided = true;

                bool isHovered = (hoveredType == type);
                glm::vec4 finalColor;

                if (isOccludedPass) {
                    // Occluded / X-Ray pass: translucent silhouette visible through geometry
                    mat.BlendMode = EBlendMode::Translucent;
                    float alpha = isPlane ? (isHovered ? 0.5f : 0.25f) : (isHovered ? 0.65f : 0.35f);
                    glm::vec3 rgb = isHovered ? glm::vec3(1.0f, 1.0f, 0.0f) : glm::vec3(color);
                    finalColor = glm::vec4(rgb, alpha);
                } else {
                    // Unoccluded pass: crisp solid handle
                    if (isPlane) {
                        mat.BlendMode = EBlendMode::Translucent;
                        float alpha = isHovered ? 0.85f : 0.55f;
                        glm::vec3 rgb = isHovered ? glm::vec3(1.0f, 1.0f, 0.0f) : glm::vec3(color);
                        finalColor = glm::vec4(rgb, alpha);
                    } else {
                        mat.BlendMode = EBlendMode::Opaque;
                        glm::vec3 rgb = isHovered ? glm::vec3(1.0f, 1.0f, 0.0f) : glm::vec3(color);
                        finalColor = glm::vec4(rgb, 1.0f);
                    }
                }
                mat.SetColor("AlbedoColor", finalColor);
                return mat;
            };

            const glm::vec4 colorX(1.0f, 0.15f, 0.15f, 1.0f);
            const glm::vec4 colorY(0.15f, 1.0f, 0.15f, 1.0f);
            const glm::vec4 colorZ(0.2f, 0.45f, 1.0f, 1.0f);

            // Alignment matrices mapping the procedural primitive (pointing along +Y from y=0 to y=1)
            // to the corresponding 3D axis (+X, +Y, +Z):
            const glm::mat4 alignY = glm::mat4(1.0f);
            const glm::mat4 alignX = glm::rotate(glm::mat4(1.0f), glm::radians(-90.0f), glm::vec3(0.0f, 0.0f, 1.0f));
            const glm::mat4 alignZ = glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f));

            if (mode == GizmoMode::Translate) {
                float rodLength = 0.72f * scaleFactor;
                float rodDiameter = 0.035f * scaleFactor;
                float coneLength = 0.22f * scaleFactor;
                float coneDiameter = 0.12f * scaleFactor;

                auto matX = getMaterial(GizmoType::TranslateX, colorX);
                auto matY = getMaterial(GizmoType::TranslateY, colorY);
                auto matZ = getMaterial(GizmoType::TranslateZ, colorZ);

                // +X Axis (Red Cylinder Shaft + Cone Arrowhead)
                glm::mat4 shaftX = gizmoMatrix * alignX * glm::scale(glm::mat4(1.0f), glm::vec3(rodDiameter, rodLength, rodDiameter));
                glm::mat4 coneX  = gizmoMatrix * alignX * glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, rodLength, 0.0f))
                                                        * glm::scale(glm::mat4(1.0f), glm::vec3(coneDiameter, coneLength, coneDiameter));
                Renderer3D::DrawCylinder(shaftX, matX);
                Renderer3D::DrawCone(coneX, matX);

                // +Y Axis (Green Cylinder Shaft + Cone Arrowhead)
                glm::mat4 shaftY = gizmoMatrix * alignY * glm::scale(glm::mat4(1.0f), glm::vec3(rodDiameter, rodLength, rodDiameter));
                glm::mat4 coneY  = gizmoMatrix * alignY * glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, rodLength, 0.0f))
                                                        * glm::scale(glm::mat4(1.0f), glm::vec3(coneDiameter, coneLength, coneDiameter));
                Renderer3D::DrawCylinder(shaftY, matY);
                Renderer3D::DrawCone(coneY, matY);

                // +Z Axis (Blue Cylinder Shaft + Cone Arrowhead)
                glm::mat4 shaftZ = gizmoMatrix * alignZ * glm::scale(glm::mat4(1.0f), glm::vec3(rodDiameter, rodLength, rodDiameter));
                glm::mat4 coneZ  = gizmoMatrix * alignZ * glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, rodLength, 0.0f))
                                                        * glm::scale(glm::mat4(1.0f), glm::vec3(coneDiameter, coneLength, coneDiameter));
                Renderer3D::DrawCylinder(shaftZ, matZ);
                Renderer3D::DrawCone(coneZ, matZ);

                // Planar handles (XY = Cyan, YZ = Magenta, XZ = Yellow)
                if (!isOccludedPass) RenderCommand::SetDepthMask(false);
                auto matXY = getMaterial(GizmoType::TranslateXY, { 0.0f, 0.85f, 1.0f, 0.55f }, true);
                auto matYZ = getMaterial(GizmoType::TranslateYZ, { 1.0f, 0.15f, 0.85f, 0.55f }, true);
                auto matXZ = getMaterial(GizmoType::TranslateXZ, { 1.0f, 0.9f, 0.1f, 0.55f }, true);

                glm::mat4 planeXY = gizmoMatrix * glm::translate(glm::mat4(1.0f), glm::vec3(0.24f * scaleFactor, 0.24f * scaleFactor, 0.0f))
                                                * glm::scale(glm::mat4(1.0f), glm::vec3(0.18f * scaleFactor, 0.18f * scaleFactor, 0.015f * scaleFactor));
                glm::mat4 planeYZ = gizmoMatrix * glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.24f * scaleFactor, 0.24f * scaleFactor))
                                                * glm::scale(glm::mat4(1.0f), glm::vec3(0.015f * scaleFactor, 0.18f * scaleFactor, 0.18f * scaleFactor));
                glm::mat4 planeXZ = gizmoMatrix * glm::translate(glm::mat4(1.0f), glm::vec3(0.24f * scaleFactor, 0.0f, 0.24f * scaleFactor))
                                                * glm::scale(glm::mat4(1.0f), glm::vec3(0.18f * scaleFactor, 0.015f * scaleFactor, 0.18f * scaleFactor));
                Renderer3D::DrawCube(planeXY, matXY);
                Renderer3D::DrawCube(planeYZ, matYZ);
                Renderer3D::DrawCube(planeXZ, matXZ);
                if (!isOccludedPass) RenderCommand::SetDepthMask(true);

            } else if (mode == GizmoMode::Scale) {
                float rodLength = 0.72f * scaleFactor;
                float rodDiameter = 0.035f * scaleFactor;
                float capSize = 0.12f * scaleFactor;
                float capPos = 0.78f * scaleFactor;

                auto matX = getMaterial(GizmoType::ScaleX, colorX);
                auto matY = getMaterial(GizmoType::ScaleY, colorY);
                auto matZ = getMaterial(GizmoType::ScaleZ, colorZ);
                auto matGlobal = getMaterial(GizmoType::ScaleGlobal, { 0.95f, 0.95f, 0.95f, 1.0f });

                // +X Axis (Shaft + Box Cap)
                glm::mat4 shaftX = gizmoMatrix * alignX * glm::scale(glm::mat4(1.0f), glm::vec3(rodDiameter, rodLength, rodDiameter));
                glm::mat4 capX   = gizmoMatrix * glm::translate(glm::mat4(1.0f), glm::vec3(capPos, 0.0f, 0.0f))
                                               * glm::scale(glm::mat4(1.0f), glm::vec3(capSize));
                Renderer3D::DrawCylinder(shaftX, matX);
                Renderer3D::DrawCube(capX, matX);

                // +Y Axis (Shaft + Box Cap)
                glm::mat4 shaftY = gizmoMatrix * alignY * glm::scale(glm::mat4(1.0f), glm::vec3(rodDiameter, rodLength, rodDiameter));
                glm::mat4 capY   = gizmoMatrix * glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, capPos, 0.0f))
                                               * glm::scale(glm::mat4(1.0f), glm::vec3(capSize));
                Renderer3D::DrawCylinder(shaftY, matY);
                Renderer3D::DrawCube(capY, matY);

                // +Z Axis (Shaft + Box Cap)
                glm::mat4 shaftZ = gizmoMatrix * alignZ * glm::scale(glm::mat4(1.0f), glm::vec3(rodDiameter, rodLength, rodDiameter));
                glm::mat4 capZ   = gizmoMatrix * glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, capPos))
                                               * glm::scale(glm::mat4(1.0f), glm::vec3(capSize));
                Renderer3D::DrawCylinder(shaftZ, matZ);
                Renderer3D::DrawCube(capZ, matZ);

                // Center Box (Global Scale)
                float centerSize = 0.18f * scaleFactor;
                glm::mat4 centerModel = gizmoMatrix * glm::scale(glm::mat4(1.0f), glm::vec3(centerSize));
                Renderer3D::DrawCube(centerModel, matGlobal);

            } else if (mode == GizmoMode::Rotate) {
                float ringRadius = 0.75f * scaleFactor;
                glm::mat4 ringScale = glm::scale(glm::mat4(1.0f), glm::vec3(ringRadius));

                auto matX = getMaterial(GizmoType::RotateX, colorX);
                auto matY = getMaterial(GizmoType::RotateY, colorY);
                auto matZ = getMaterial(GizmoType::RotateZ, colorZ);

                // Torus is created in XZ plane around Y axis.
                // Y Ring (Green) - around Y axis (in XZ plane)
                glm::mat4 alignRingY = glm::mat4(1.0f);
                glm::mat4 ringModelY = gizmoMatrix * alignRingY * ringScale;
                Renderer3D::DrawTorus(ringModelY, matY);

                // X Ring (Red) - around X axis (in YZ plane)
                glm::mat4 alignRingX = glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(0.0f, 0.0f, 1.0f));
                glm::mat4 ringModelX = gizmoMatrix * alignRingX * ringScale;
                Renderer3D::DrawTorus(ringModelX, matX);

                // Z Ring (Blue) - around Z axis (in XY plane)
                glm::mat4 alignRingZ = glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
                glm::mat4 ringModelZ = gizmoMatrix * alignRingZ * ringScale;
                Renderer3D::DrawTorus(ringModelZ, matZ);
            }
        };

        // --------------------------------------------------------------------------------
        // PASS 1: Occluded / X-Ray Silhouette Pass (GL_GREATER)
        // Renders parts of the gizmo buried inside or behind scene meshes as a translucent silhouette.
        // --------------------------------------------------------------------------------
        RenderCommand::SetDepthTest(true);
        RenderCommand::SetDepthFunc(ECompareFunction::Greater);
        RenderCommand::SetDepthMask(false);
        RenderCommand::SetBlend(true);
        RenderCommand::SetBlendFunc(EBlendFactor::SrcAlpha, EBlendFactor::OneMinusSrcAlpha);

        renderAllHandles(true);

        // --------------------------------------------------------------------------------
        // PASS 2: Unoccluded / Solid Pass (GL_LEQUAL)
        // Renders in-front parts of the gizmo fully opaque and crisp.
        // --------------------------------------------------------------------------------
        RenderCommand::SetDepthTest(true);
        RenderCommand::SetDepthFunc(ECompareFunction::LessEqual);
        RenderCommand::SetDepthMask(true);

        renderAllHandles(false);

        // --------------------------------------------------------------------------------
        // Restore default rendering state
        // --------------------------------------------------------------------------------
        RenderCommand::SetDepthFunc(ECompareFunction::Less);
        RenderCommand::SetDepthMask(true);
        RenderCommand::SetBlend(false);
    }

    bool Gizmo::HitTest2D(const glm::vec2& worldPos, const Engivix::TransformComponent& transform, GizmoType& outType) {
        if (worldPos.x >= transform.Translation.x + 0.2f && worldPos.x <= transform.Translation.x + 0.5f &&
            worldPos.y >= transform.Translation.y - 0.05f && worldPos.y <= transform.Translation.y + 0.05f) 
        {
            outType = GizmoType::TranslateX;
            return true;
        }

        if (worldPos.x >= transform.Translation.x - 0.05f && worldPos.x <= transform.Translation.x + 0.05f &&
            worldPos.y >= transform.Translation.y + 0.2f && worldPos.y <= transform.Translation.y + 0.5f) 
        {
            outType = GizmoType::TranslateY;
            return true;
        }

        outType = GizmoType::None;
        return false;
    }

    glm::vec3 Gizmo::CalculateTranslationDelta(
        const glm::vec2& mouseDelta,
        GizmoType activeGizmo,
        const Engivix::TransformComponent& transform,
        const glm::mat4& viewProj,
        const glm::vec4& viewportRect,
        bool isWorldSpace,
        bool fineSpeed,
        const glm::vec2* currentMousePos
    ) {
        if (activeGizmo == GizmoType::None || (mouseDelta.x == 0.0f && mouseDelta.y == 0.0f)) {
            return glm::vec3(0.0f);
        }

        glm::mat4 rotation = glm::mat4(1.0f);
        if (!isWorldSpace) {
            rotation = glm::rotate(glm::mat4(1.0f), transform.Rotation.z, glm::vec3(0.0f, 0.0f, 1.0f))
                     * glm::rotate(glm::mat4(1.0f), transform.Rotation.y, glm::vec3(0.0f, 1.0f, 0.0f))
                     * glm::rotate(glm::mat4(1.0f), transform.Rotation.x, glm::vec3(1.0f, 0.0f, 0.0f));
        }

        glm::vec3 axisX = glm::normalize(glm::vec3(rotation * glm::vec4(1.0f, 0.0f, 0.0f, 0.0f)));
        glm::vec3 axisY = glm::normalize(glm::vec3(rotation * glm::vec4(0.0f, 1.0f, 0.0f, 0.0f)));
        glm::vec3 axisZ = glm::normalize(glm::vec3(rotation * glm::vec4(0.0f, 0.0f, 1.0f, 0.0f)));

        float vpX = viewportRect.x;
        float vpY = viewportRect.y;
        float vpW = (viewportRect.z > 1.0f) ? viewportRect.z : 1280.0f;
        float vpH = (viewportRect.w > 1.0f) ? viewportRect.w : 720.0f;

        auto projectToScreen = [&](const glm::vec3& worldPos) -> glm::vec2 {
            glm::vec4 clip = viewProj * glm::vec4(worldPos, 1.0f);
            if (std::abs(clip.w) < 1e-6f) return glm::vec2(0.0f);
            glm::vec3 ndc = glm::vec3(clip) / clip.w;
            float screenX = vpX + (ndc.x * 0.5f + 0.5f) * vpW;
            float screenY = vpY + (1.0f - (ndc.y * 0.5f + 0.5f)) * vpH;
            return glm::vec2(screenX, screenY);
        };

        glm::vec3 origin = transform.Translation;
        glm::vec2 screenOrigin = projectToScreen(origin);
        float testLen = 1.0f;

        auto getAxisScreenDir = [&](const glm::vec3& axisDir, float& outWorldUnitsPerPixel) -> glm::vec2 {
            glm::vec2 screenPt = projectToScreen(origin + axisDir * testLen);
            glm::vec2 dir = screenPt - screenOrigin;
            float len = glm::length(dir);
            if (len > 1e-4f) {
                outWorldUnitsPerPixel = testLen / len;
                return dir / len;
            }
            outWorldUnitsPerPixel = 0.05f;
            return glm::vec2(1.0f, 0.0f);
        };

        float speedMult = fineSpeed ? 0.1f : 1.0f;
        glm::vec3 moveDelta(0.0f);

        glm::mat4 invVP = glm::inverse(viewProj);
        auto screenToRay = [&](const glm::vec2& screenPos, glm::vec3& outOrigin, glm::vec3& outDir) {
            float ndcX = ((screenPos.x - vpX) / vpW) * 2.0f - 1.0f;
            float ndcY = 1.0f - ((screenPos.y - vpY) / vpH) * 2.0f;
            glm::vec4 pNear = invVP * glm::vec4(ndcX, ndcY, -1.0f, 1.0f);
            if (std::abs(pNear.w) > 1e-6f) pNear /= pNear.w;
            glm::vec4 pFar = invVP * glm::vec4(ndcX, ndcY, 1.0f, 1.0f);
            if (std::abs(pFar.w) > 1e-6f) pFar /= pFar.w;
            outOrigin = glm::vec3(pNear);
            outDir = glm::normalize(glm::vec3(pFar - pNear));
        };

        auto intersectRayPlane = [&](const glm::vec3& rayO, const glm::vec3& rayD, const glm::vec3& planeP, const glm::vec3& planeN, glm::vec3& outHit) -> bool {
            float denom = glm::dot(rayD, planeN);
            if (std::abs(denom) < 0.02f) return false;
            float t = glm::dot(planeP - rayO, planeN) / denom;
            if (t < 0.0f) return false;
            outHit = rayO + rayD * t;
            return true;
        };

        glm::vec2 prevScreenPos = currentMousePos ? (*currentMousePos - mouseDelta) : screenOrigin;
        glm::vec2 currScreenPos = currentMousePos ? *currentMousePos : (screenOrigin + mouseDelta);

        glm::vec3 prevRayO(0.0f), prevRayD(0.0f);
        glm::vec3 currRayO(0.0f), currRayD(0.0f);
        screenToRay(prevScreenPos, prevRayO, prevRayD);
        screenToRay(currScreenPos, currRayO, currRayD);

        auto projectRayPlaneAxis = [&](const glm::vec3& axisDir) -> glm::vec3 {
            // Find plane containing axisDir facing the camera ray
            glm::vec3 planeN = glm::cross(axisDir, glm::cross(prevRayD, axisDir));
            if (glm::length(planeN) < 1e-4f) {
                glm::vec3 altUp = (std::abs(axisDir.y) > 0.9f) ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
                planeN = glm::cross(axisDir, altUp);
            }
            planeN = glm::normalize(planeN);

            glm::vec3 hitPrev(0.0f), hitCurr(0.0f);
            bool okPrev = currentMousePos ? intersectRayPlane(prevRayO, prevRayD, origin, planeN, hitPrev) : true;
            if (!currentMousePos) hitPrev = origin;
            bool okCurr = intersectRayPlane(currRayO, currRayD, origin, planeN, hitCurr);

            if (okPrev && okCurr) {
                glm::vec3 delta = hitCurr - hitPrev;
                return axisDir * (glm::dot(delta, axisDir) * speedMult);
            }

            // Fallback to screen projection
            float wpp = 0.05f;
            glm::vec2 sDir = getAxisScreenDir(axisDir, wpp);
            float dAlong = glm::dot(mouseDelta, sDir);
            return axisDir * (dAlong * wpp * speedMult);
        };

        auto projectRayPlane2D = [&](const glm::vec3& planeNormal, const glm::vec3& axisA, const glm::vec3& axisB) -> glm::vec3 {
            glm::vec3 hitPrev(0.0f), hitCurr(0.0f);
            bool okPrev = currentMousePos ? intersectRayPlane(prevRayO, prevRayD, origin, planeNormal, hitPrev) : true;
            if (!currentMousePos) hitPrev = origin;
            bool okCurr = intersectRayPlane(currRayO, currRayD, origin, planeNormal, hitCurr);

            if (okPrev && okCurr) {
                glm::vec3 delta = hitCurr - hitPrev;
                float dA = glm::dot(delta, axisA);
                float dB = glm::dot(delta, axisB);
                return (axisA * dA + axisB * dB) * speedMult;
            }

            // Fallback to screen projection
            float wppA = 0.05f, wppB = 0.05f;
            glm::vec2 sDirA = getAxisScreenDir(axisA, wppA);
            glm::vec2 sDirB = getAxisScreenDir(axisB, wppB);
            float dA = glm::dot(mouseDelta, sDirA) * wppA;
            float dB = glm::dot(mouseDelta, sDirB) * wppB;
            return (axisA * dA + axisB * dB) * speedMult;
        };

        switch (activeGizmo) {
            case GizmoType::TranslateX: {
                moveDelta = projectRayPlaneAxis(axisX);
                break;
            }
            case GizmoType::TranslateY: {
                moveDelta = projectRayPlaneAxis(axisY);
                break;
            }
            case GizmoType::TranslateZ: {
                moveDelta = projectRayPlaneAxis(axisZ);
                break;
            }
            case GizmoType::TranslateXY: {
                moveDelta = projectRayPlane2D(axisZ, axisX, axisY);
                break;
            }
            case GizmoType::TranslateYZ: {
                moveDelta = projectRayPlane2D(axisX, axisY, axisZ);
                break;
            }
            case GizmoType::TranslateXZ: {
                moveDelta = projectRayPlane2D(axisY, axisX, axisZ);
                break;
            }
            default:
                break;
        }

        return moveDelta;
    }

    glm::vec3 Gizmo::CalculateScaleDelta(
        const glm::vec2& mouseDelta,
        GizmoType activeGizmo,
        const Engivix::TransformComponent& transform,
        const glm::mat4& viewProj,
        const glm::vec4& viewportRect,
        bool isWorldSpace,
        bool fineSpeed
    ) {
        if (activeGizmo == GizmoType::None || (mouseDelta.x == 0.0f && mouseDelta.y == 0.0f)) {
            return glm::vec3(0.0f);
        }

        glm::mat4 rotation = glm::mat4(1.0f);
        if (!isWorldSpace) {
            rotation = glm::rotate(glm::mat4(1.0f), transform.Rotation.z, glm::vec3(0.0f, 0.0f, 1.0f))
                     * glm::rotate(glm::mat4(1.0f), transform.Rotation.y, glm::vec3(0.0f, 1.0f, 0.0f))
                     * glm::rotate(glm::mat4(1.0f), transform.Rotation.x, glm::vec3(1.0f, 0.0f, 0.0f));
        }

        glm::vec3 axisX = glm::normalize(glm::vec3(rotation * glm::vec4(1.0f, 0.0f, 0.0f, 0.0f)));
        glm::vec3 axisY = glm::normalize(glm::vec3(rotation * glm::vec4(0.0f, 1.0f, 0.0f, 0.0f)));
        glm::vec3 axisZ = glm::normalize(glm::vec3(rotation * glm::vec4(0.0f, 0.0f, 1.0f, 0.0f)));

        float vpX = viewportRect.x;
        float vpY = viewportRect.y;
        float vpW = (viewportRect.z > 1.0f) ? viewportRect.z : 1280.0f;
        float vpH = (viewportRect.w > 1.0f) ? viewportRect.w : 720.0f;

        auto projectToScreen = [&](const glm::vec3& worldPos) -> glm::vec2 {
            glm::vec4 clip = viewProj * glm::vec4(worldPos, 1.0f);
            if (std::abs(clip.w) < 1e-6f) return glm::vec2(0.0f);
            glm::vec3 ndc = glm::vec3(clip) / clip.w;
            float screenX = vpX + (ndc.x * 0.5f + 0.5f) * vpW;
            float screenY = vpY + (1.0f - (ndc.y * 0.5f + 0.5f)) * vpH;
            return glm::vec2(screenX, screenY);
        };

        glm::vec3 origin = transform.Translation;
        glm::vec2 screenOrigin = projectToScreen(origin);
        float testLen = 1.0f;

        auto getAxisScreenDir = [&](const glm::vec3& axisDir) -> glm::vec2 {
            glm::vec2 screenPt = projectToScreen(origin + axisDir * testLen);
            glm::vec2 dir = screenPt - screenOrigin;
            float len = glm::length(dir);
            if (len > 1e-4f) return dir / len;
            return glm::vec2(1.0f, 0.0f);
        };

        float speed = fineSpeed ? 0.002f : 0.02f;
        glm::vec3 scaleDelta(0.0f);

        switch (activeGizmo) {
            case GizmoType::ScaleX: {
                glm::vec2 sDir = getAxisScreenDir(axisX);
                scaleDelta.x = glm::dot(mouseDelta, sDir) * speed;
                break;
            }
            case GizmoType::ScaleY: {
                glm::vec2 sDir = getAxisScreenDir(axisY);
                scaleDelta.y = glm::dot(mouseDelta, sDir) * speed;
                break;
            }
            case GizmoType::ScaleZ: {
                glm::vec2 sDir = getAxisScreenDir(axisZ);
                scaleDelta.z = glm::dot(mouseDelta, sDir) * speed;
                break;
            }
            case GizmoType::ScaleGlobal: {
                float s = (mouseDelta.x - mouseDelta.y) * 0.5f * speed;
                scaleDelta = glm::vec3(s);
                break;
            }
            default:
                break;
        }

        return scaleDelta;
    }

    float Gizmo::CalculateRotationDelta(
        const glm::vec2& mouseDelta,
        const glm::vec2& mousePos,
        GizmoType activeGizmo,
        const Engivix::TransformComponent& transform,
        const glm::mat4& viewMatrix,
        const glm::mat4& viewProj,
        const glm::vec4& viewportRect,
        bool isWorldSpace,
        bool fineSpeed
    ) {
        if (activeGizmo == GizmoType::None || (mouseDelta.x == 0.0f && mouseDelta.y == 0.0f)) {
            return 0.0f;
        }

        glm::mat4 rotation = glm::mat4(1.0f);
        if (!isWorldSpace) {
            rotation = glm::rotate(glm::mat4(1.0f), transform.Rotation.z, glm::vec3(0.0f, 0.0f, 1.0f))
                     * glm::rotate(glm::mat4(1.0f), transform.Rotation.y, glm::vec3(0.0f, 1.0f, 0.0f))
                     * glm::rotate(glm::mat4(1.0f), transform.Rotation.x, glm::vec3(1.0f, 0.0f, 0.0f));
        }

        glm::vec3 rotAxis(0.0f);
        switch (activeGizmo) {
            case GizmoType::RotateX:
                rotAxis = glm::normalize(glm::vec3(rotation * glm::vec4(1.0f, 0.0f, 0.0f, 0.0f)));
                break;
            case GizmoType::RotateY:
                rotAxis = glm::normalize(glm::vec3(rotation * glm::vec4(0.0f, 1.0f, 0.0f, 0.0f)));
                break;
            case GizmoType::RotateZ:
                rotAxis = glm::normalize(glm::vec3(rotation * glm::vec4(0.0f, 0.0f, 1.0f, 0.0f)));
                break;
            default:
                return 0.0f;
        }

        float vpX = viewportRect.x;
        float vpY = viewportRect.y;
        float vpW = (viewportRect.z > 1.0f) ? viewportRect.z : 1280.0f;
        float vpH = (viewportRect.w > 1.0f) ? viewportRect.w : 720.0f;

        auto projectToScreen = [&](const glm::vec3& worldPos) -> glm::vec2 {
            glm::vec4 clip = viewProj * glm::vec4(worldPos, 1.0f);
            if (std::abs(clip.w) < 1e-6f) return glm::vec2(0.0f);
            glm::vec3 ndc = glm::vec3(clip) / clip.w;
            float screenX = vpX + (ndc.x * 0.5f + 0.5f) * vpW;
            float screenY = vpY + (1.0f - (ndc.y * 0.5f + 0.5f)) * vpH;
            return glm::vec2(screenX, screenY);
        };

        glm::vec3 origin = transform.Translation;
        glm::vec2 screenOrigin = projectToScreen(origin);

        glm::mat4 invView = glm::inverse(viewMatrix);
        glm::vec3 camPos = glm::vec3(invView[3]);
        glm::vec3 camToObj = glm::normalize(origin - camPos);

        glm::vec2 r = mousePos - screenOrigin;
        float facing = glm::dot(rotAxis, -camToObj);

        float rotInput = 0.0f;
        if (std::abs(facing) > 0.2f && glm::length(r) > 10.0f) {
            glm::vec2 tDir = glm::normalize(glm::vec2(-r.y, r.x));
            rotInput = glm::dot(mouseDelta, tDir) * (facing > 0.0f ? 1.0f : -1.0f);
        } else {
            glm::vec2 screenAxisPt = projectToScreen(origin + rotAxis * 1.0f);
            glm::vec2 sDir = screenAxisPt - screenOrigin;
            float len = glm::length(sDir);
            if (len > 1e-4f) {
                sDir /= len;
                glm::vec2 sPerp(-sDir.y, sDir.x);
                rotInput = glm::dot(mouseDelta, sPerp);
            } else {
                rotInput = mouseDelta.x;
            }
        }

        float speed = fineSpeed ? 0.002f : 0.02f;
        return rotInput * speed;
    }

}
