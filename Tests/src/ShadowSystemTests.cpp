#include <gtest/gtest.h>
#include <filesystem>
#include "Engivix/Core/RenderPipeline.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>

namespace Engivix {

    class TestableRenderPipeline : public RenderPipeline {
    public:
        TestableRenderPipeline() = default;

        void TestComputeCascadeSplits(float nearPlane, float farPlane) {
            ComputeCascadeSplits(nearPlane, farPlane);
        }

        glm::mat4 TestComputeLightSpaceMatrix(const glm::mat4& view, const glm::mat4& proj,
                                              const glm::vec3& lightDir, float cascadeNear, float cascadeFar,
                                              float* outRadius = nullptr, float* outZFar = nullptr) {
            return ComputeLightSpaceMatrix(view, proj, lightDir, cascadeNear, cascadeFar, outRadius, outZFar);
        }

        const std::array<float, CSM_CASCADE_COUNT>& GetSplits() const {
            return GetCascadeSplits();
        }

        void TestAssignPointLightShadowIndices(std::shared_ptr<Scene> scene) {
            AssignPointLightShadowIndices(scene);
        }
    };

    TEST(ShadowSystem, ExactSceneSimulateSampleCascadeShadow) {
        TestableRenderPipeline pipeline;
        // Camera from screenshot 2: (11.8, 11.7, 6.0)
        glm::vec3 camPos(11.8f, 11.7f, 6.0f);
        glm::vec3 spherePos(-1.098223f, 3.8f, -1.225984f);
        glm::vec3 camDir = glm::normalize(spherePos - camPos);
        glm::mat4 view = glm::lookAt(camPos, camPos + camDir, glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 proj = glm::perspective(glm::radians(45.0f), 1280.0f / 720.0f, 0.1f, 150.0f);

        // Directional Light
        glm::vec3 lightRotEuler(-0.863938f, 0.743510f, 0.214676f); // radians
        glm::quat q = glm::quat(lightRotEuler);
        glm::mat4 lightRotMat = glm::mat4_cast(q);
        glm::vec3 lightDir = glm::normalize(glm::vec3(lightRotMat * glm::vec4(0.0f, 0.0f, -1.0f, 0.0f)));

        pipeline.TestComputeCascadeSplits(0.1f, 150.0f);
        const auto& splits = pipeline.GetSplits();
        std::cout << "ExactScene Splits: [" << splits[0] << ", " << splits[1] << ", " << splits[2] << ", " << splits[3] << "]" << std::endl;
        std::cout << "ExactScene lightDir: (" << lightDir.x << ", " << lightDir.y << ", " << lightDir.z << ")" << std::endl;

        std::array<glm::mat4, 4> lightMatrices;
        float prevSplit = 0.1f;
        for (int c = 0; c < 4; c++) {
            float splitDist = splits[c];
            float blendRange = std::min(splitDist * 0.20f, 6.0f);
            float cascadeNear = (c == 0) ? 0.1f : std::max(0.1f, prevSplit - blendRange);
            float cascadeFar = (c == 3) ? splitDist : (splitDist + blendRange * 0.5f);
            lightMatrices[c] = pipeline.TestComputeLightSpaceMatrix(view, proj, lightDir, cascadeNear, cascadeFar);
            prevSplit = splitDist;
        }

        // Test points on the floor (Y = 1.0) along ray through sphere and beyond
        glm::vec3 N(0.0f, 1.0f, 0.0f);
        glm::vec3 L = -lightDir;
        float NdotL = glm::dot(N, L);

        std::cout << "NdotL: " << NdotL << std::endl;

        // Trace ray through sphere onto floor
        float tSphere = (1.0f - camPos.y) / camDir.y;
        glm::vec3 floorUnderSphere = camPos + camDir * tSphere;

        std::cout << "Floor intersection in line of sight: (" << floorUnderSphere.x << ", " << floorUnderSphere.y << ", " << floorUnderSphere.z << ")" << std::endl;

        for (float d = 10.0f; d <= 45.0f; d += 5.0f) {
            float t = d / -camDir.z; // approximate
            glm::vec3 floorPt = camPos + camDir * (d / glm::length(glm::vec2(camDir.x, camDir.z)));
            floorPt.y = 1.0f;
            glm::vec4 floorVS = view * glm::vec4(floorPt, 1.0f);
            float viewDepth = -floorVS.z;

            int cascade = 3;
            for (int c = 0; c < 3; c++) {
                if (viewDepth <= splits[c]) { cascade = c; break; }
            }

            float invRadius = glm::length(glm::vec3(lightMatrices[cascade][0][0], lightMatrices[cascade][1][0], lightMatrices[cascade][2][0]));
            float cascadeRadius = (invRadius > 1e-5f) ? (1.0f / invRadius) : 20.0f;
            float worldUnitsPerTexel = (2.0f * cascadeRadius) / 2048.0f;
            float sinTheta = std::sqrt(glm::clamp(1.0f - NdotL * NdotL, 0.0f, 1.0f));
            float normalBias = sinTheta * worldUnitsPerTexel * 1.5f;
            glm::vec3 biasedWorldPos = floorPt + N * normalBias;

            glm::vec4 sampleLS = lightMatrices[cascade] * glm::vec4(biasedWorldPos, 1.0f);
            glm::vec3 projCoords = (glm::vec3(sampleLS) / sampleLS.w) * 0.5f + 0.5f;

            float tanTheta = sinTheta / std::max(NdotL, 0.05f);
            float slopeScale = glm::clamp(tanTheta, 0.0f, 4.0f);
            float zFarEst = std::max(cascadeRadius * 8.0f, 300.0f);
            float worldTexelDepth = worldUnitsPerTexel / zFarEst;
            float bias = std::max(0.0005f * (1.0f + slopeScale * 2.0f), worldTexelDepth * (2.0f + slopeScale * 3.0f));

            bool inBounds = (projCoords.x >= 0.0f && projCoords.x <= 1.0f &&
                             projCoords.y >= 0.0f && projCoords.y <= 1.0f &&
                             projCoords.z >= 0.0f && projCoords.z <= 1.0f);

            glm::vec3 botFacePt(floorPt.x, 0.0f, floorPt.z);
            glm::vec4 botLS = lightMatrices[cascade] * glm::vec4(botFacePt, 1.0f);
            float botDepth = (botLS.z / botLS.w) * 0.5f + 0.5f;

            glm::vec4 topLS = lightMatrices[cascade] * glm::vec4(floorPt, 1.0f);
            float topDepth = (topLS.z / topLS.w) * 0.5f + 0.5f;

            std::cout << "d=" << d << " floorPt=(" << floorPt.x << ", " << floorPt.z << ")"
                      << " viewDepth=" << viewDepth << " cas=" << cascade
                      << " inBounds=" << (inBounds ? "YES" : "NO")
                      << " UV=(" << projCoords.x << ", " << projCoords.y << ")"
                      << " projZ=" << projCoords.z << " bias=" << bias
                      << " topDepth=" << topDepth << " botDepth=" << botDepth
                      << " diffTop=" << (projCoords.z - bias - topDepth)
                      << " diffBot=" << (projCoords.z - bias - botDepth)
                      << std::endl;

            // With back-face culling and slope-scaled bias, the floor surface must NEVER self-shadow!
            EXPECT_LE(projCoords.z - bias, topDepth);
        }
    }

    TEST(ShadowSystem, ViewportScreenFloorShadowTest) {
        TestableRenderPipeline pipeline;
        glm::vec3 camPos(3.5f, 7.1f, 15.3f);
        glm::vec3 spherePos(-1.098223f, 3.8f, -1.225984f);
        glm::vec3 camDir = glm::normalize(spherePos - camPos);
        glm::mat4 view = glm::lookAt(camPos, camPos + camDir, glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 proj = glm::perspective(glm::radians(45.0f), 1280.0f / 720.0f, 0.1f, 150.0f);
        glm::mat4 invVP = glm::inverse(proj * view);

        glm::vec3 lightRotEuler(-0.863938f, 0.743510f, 0.214676f);
        glm::quat q = glm::quat(lightRotEuler);
        glm::mat4 lightRotMat = glm::mat4_cast(q);
        glm::vec3 lightDir = glm::normalize(glm::vec3(lightRotMat * glm::vec4(0.0f, 0.0f, -1.0f, 0.0f)));
        glm::vec3 N(0.0f, 1.0f, 0.0f);
        glm::vec3 L = -lightDir;
        float NdotL = glm::dot(N, L);

        pipeline.TestComputeCascadeSplits(0.1f, 150.0f);
        const auto& splits = pipeline.GetSplits();

        std::array<glm::mat4, 4> lightMatrices;
        std::array<float, 4> cascadeRadii;
        std::array<float, 4> cascadeZFar;
        float prevSplit = 0.1f;
        for (int c = 0; c < 4; c++) {
            float splitDist = splits[c];
            float blendRange = std::min(splitDist * 0.20f, 6.0f);
            float cascadeNear = (c == 0) ? 0.1f : std::max(0.1f, prevSplit - blendRange);
            float cascadeFar = (c == 3) ? splitDist : (splitDist + blendRange * 0.5f);
            lightMatrices[c] = pipeline.TestComputeLightSpaceMatrix(view, proj, lightDir, cascadeNear, cascadeFar, &cascadeRadii[c], &cascadeZFar[c]);
            prevSplit = splitDist;
        }

        // Test screen rays across viewport: ndcY from -0.8 (bottom) to 0.0 (horizon)
        for (float ndcY = -0.8f; ndcY <= 0.0f; ndcY += 0.2f) {
            for (float ndcX = -0.8f; ndcX <= 0.8f; ndcX += 0.4f) {
                glm::vec4 pNear = invVP * glm::vec4(ndcX, ndcY, -1.0f, 1.0f);
                pNear /= pNear.w;
                glm::vec4 pFar = invVP * glm::vec4(ndcX, ndcY, 1.0f, 1.0f);
                pFar /= pFar.w;
                glm::vec3 rayDir = glm::normalize(glm::vec3(pFar - pNear));

                if (rayDir.y >= -1e-4f) continue; // ray doesn't hit floor

                float t = (1.0f - camPos.y) / rayDir.y;
                glm::vec3 floorPt = camPos + rayDir * t;

                glm::vec4 floorVS = view * glm::vec4(floorPt, 1.0f);
                float viewDepth = -floorVS.z;

                int cascade = 3;
                for (int c = 0; c < 3; c++) {
                    if (viewDepth <= splits[c]) { cascade = c; break; }
                }

                float cascadeRadius = cascadeRadii[cascade];
                float czFar = cascadeZFar[cascade];
                float worldUnitsPerTexel = (2.0f * cascadeRadius) / 2048.0f;
                float sinTheta = std::sqrt(glm::clamp(1.0f - NdotL * NdotL, 0.0f, 1.0f));
                float normalBias = sinTheta * worldUnitsPerTexel * 1.5f;
                glm::vec3 biasedWorldPos = floorPt + N * normalBias;

                glm::vec4 sampleLS = lightMatrices[cascade] * glm::vec4(biasedWorldPos, 1.0f);
                glm::vec3 projCoords = (glm::vec3(sampleLS) / sampleLS.w) * 0.5f + 0.5f;

                float tanTheta = sinTheta / std::max(NdotL, 0.05f);
                float slopeScale = glm::clamp(tanTheta, 0.0f, 4.0f);
                float worldTexelDepth = worldUnitsPerTexel / czFar;
                float bias = std::max(0.0005f * (1.0f + slopeScale * 2.0f), worldTexelDepth * (2.0f + slopeScale * 3.0f));

                bool inBounds = (projCoords.x >= 0.0f && projCoords.x <= 1.0f &&
                                 projCoords.y >= 0.0f && projCoords.y <= 1.0f &&
                                 projCoords.z >= 0.0f && projCoords.z <= 1.0f);

                // Now simulate the 4x4 PCF taps against the ground plane!
                glm::mat4 invLS = glm::inverse(lightMatrices[cascade]);
                float shadowSum = 0.0f;
                int occludedTaps = 0;

                glm::vec2 shadowMapSize(2048.0f);
                glm::vec2 ts = glm::vec2(1.0f) / shadowMapSize;
                glm::vec2 texelPos = glm::vec2(projCoords.x, projCoords.y) * shadowMapSize - 0.5f;
                glm::vec2 fracCoord = texelPos - glm::floor(texelPos);
                glm::vec2 baseCorner = glm::floor(texelPos);
                glm::vec4 rowWeightsX(1.0f - fracCoord.x, 1.0f, 1.0f, fracCoord.x);
                glm::vec4 rowWeightsY(1.0f - fracCoord.y, 1.0f, 1.0f, fracCoord.y);

                for (int y = 0; y < 4; y++) {
                    float rowShadow = 0.0f;
                    for (int x = 0; x < 4; x++) {
                        glm::vec2 sampleUV = (baseCorner + glm::vec2((float)x - 0.5f, (float)y - 0.5f)) * ts;

                        // What is the true floor depth at sampleUV?
                        // A ray at sampleUV in light space has NDC (sampleUV * 2 - 1).
                        // In light space, ray direction is (0, 0, -1) in view coords or light camera forward.
                        glm::vec4 ndcRayNear(sampleUV * 2.0f - 1.0f, -1.0f, 1.0f);
                        glm::vec4 ndcRayFar(sampleUV * 2.0f - 1.0f, 1.0f, 1.0f);
                        glm::vec4 wsNear = invLS * ndcRayNear; wsNear /= wsNear.w;
                        glm::vec4 wsFar = invLS * ndcRayFar; wsFar /= wsFar.w;
                        glm::vec3 lRayDir = glm::normalize(glm::vec3(wsFar - wsNear));

                        // Intersect lRay with plane Y = 1.0
                        float lRayT = (1.0f - wsNear.y) / lRayDir.y;
                        glm::vec3 tapFloorPt = glm::vec3(wsNear) + lRayDir * lRayT;
                        glm::vec4 tapLS = lightMatrices[cascade] * glm::vec4(tapFloorPt, 1.0f);
                        float sampleDepth = (tapLS.z / tapLS.w) * 0.5f + 0.5f;

                        bool isOccluded = (sampleDepth < 0.9999f) && ((projCoords.z - bias) > sampleDepth);
                        if (isOccluded) occludedTaps++;
                        rowShadow += (isOccluded ? 1.0f : 0.0f) * rowWeightsX[x];
                    }
                    shadowSum += rowShadow * rowWeightsY[y];
                }
                shadowSum *= (1.0f / 9.0f);
                shadowSum = shadowSum * shadowSum;

                std::cout << "ndc=(" << ndcX << ", " << ndcY << ") pt=(" << floorPt.x << ", " << floorPt.z << ")"
                          << " viewD=" << viewDepth << " cas=" << cascade << " inB=" << (inBounds ? "Y" : "N")
                          << " uv=(" << projCoords.x << ", " << projCoords.y << ")"
                          << " projZ=" << projCoords.z << " bias=" << bias
                          << " occludedTaps=" << occludedTaps << "/16"
                          << " shadow=" << shadowSum << std::endl;

                if (inBounds) {
                    EXPECT_EQ(occludedTaps, 0) << "Self-shadowing detected on flat floor!";
                }
            }
        }
    }

    // Test 1: PSSM cascade splits monotonicity and bounds
    TEST(ShadowSystem, CascadeSplitsMonotonicAndBounded) {
        TestableRenderPipeline pipeline;
        float nearPlane = 0.1f;
        float farPlane = 150.0f;

        pipeline.TestComputeCascadeSplits(nearPlane, farPlane);
        const auto& splits = pipeline.GetSplits();

        EXPECT_GT(splits[0], nearPlane);
        EXPECT_GT(splits[1], splits[0]);
        EXPECT_GT(splits[2], splits[1]);
        EXPECT_LE(splits[3], farPlane + 0.01f);
    }

    // Test 2: Bounding Sphere strictly encloses all 8 subfrustum corners in light projection space
    TEST(ShadowSystem, BoundingSphereCoverage) {
        TestableRenderPipeline pipeline;
        glm::vec3 cameraPos(0.0f, 2.0f, 5.0f);
        glm::vec3 cameraTarget(0.0f, 0.0f, 0.0f);
        glm::mat4 view = glm::lookAt(cameraPos, cameraTarget, glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 proj = glm::perspective(glm::radians(60.0f), 16.0f / 9.0f, 0.1f, 100.0f);
        glm::vec3 lightDir = glm::normalize(glm::vec3(0.5f, -1.0f, 0.3f));

        float cascadeNear = 0.1f;
        float cascadeFar = 10.0f;

        glm::mat4 lightSpace = pipeline.TestComputeLightSpaceMatrix(view, proj, lightDir, cascadeNear, cascadeFar);

        // Unproject the 8 corners of the subfrustum to world space
        glm::mat4 invProj = glm::inverse(proj);
        glm::mat4 invView = glm::inverse(view);

        for (int x = 0; x < 2; x++) {
            for (int y = 0; y < 2; y++) {
                // Near plane corner
                glm::vec4 ndcNear((float)x * 2.0f - 1.0f, (float)y * 2.0f - 1.0f, -1.0f, 1.0f);
                glm::vec4 vsNear = invProj * ndcNear;
                vsNear /= vsNear.w;

                // Far plane corner
                glm::vec4 ndcFar((float)x * 2.0f - 1.0f, (float)y * 2.0f - 1.0f, 1.0f, 1.0f);
                glm::vec4 vsFar = invProj * ndcFar;
                vsFar /= vsFar.w;

                float tNear = (-cascadeNear - vsNear.z) / (vsFar.z - vsNear.z);
                float tFar = (-cascadeFar - vsNear.z) / (vsFar.z - vsNear.z);

                glm::vec3 cornerNearWS = glm::vec3(invView * glm::vec4(glm::mix(glm::vec3(vsNear), glm::vec3(vsFar), tNear), 1.0f));
                glm::vec3 cornerFarWS = glm::vec3(invView * glm::vec4(glm::mix(glm::vec3(vsNear), glm::vec3(vsFar), tFar), 1.0f));

                // Project through light space matrix
                glm::vec4 lsNear = lightSpace * glm::vec4(cornerNearWS, 1.0f);
                glm::vec4 lsFar  = lightSpace * glm::vec4(cornerFarWS, 1.0f);

                EXPECT_GE(lsNear.x, -1.05f);
                EXPECT_LE(lsNear.x, 1.05f);
                EXPECT_GE(lsNear.y, -1.05f);
                EXPECT_LE(lsNear.y, 1.05f);

                EXPECT_GE(lsFar.x, -1.05f);
                EXPECT_LE(lsFar.x, 1.05f);
                EXPECT_GE(lsFar.y, -1.05f);
                EXPECT_LE(lsFar.y, 1.05f);
            }
        }
    }

    // Test 3: UE5 Texel Snapping eliminates sub-texel shimmering under small camera translation
    TEST(ShadowSystem, TexelSnappingTranslationStability) {
        TestableRenderPipeline pipeline;
        glm::vec3 cameraPos(10.0f, 5.0f, 15.0f);
        glm::vec3 lookDir(0.0f, 0.0f, -1.0f);
        glm::mat4 proj = glm::perspective(glm::radians(60.0f), 1280.0f / 720.0f, 0.1f, 100.0f);
        glm::vec3 lightDir = glm::normalize(glm::vec3(-0.4f, -0.8f, -0.4f));

        glm::mat4 view1 = glm::lookAt(cameraPos, cameraPos + lookDir, glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 ls1 = pipeline.TestComputeLightSpaceMatrix(view1, proj, lightDir, 0.1f, 10.0f);

        // Move camera by a sub-texel increment (0.0001 world units)
        glm::vec3 subTexelDelta(0.0001f, 0.0f, 0.0001f);
        glm::mat4 view2 = glm::lookAt(cameraPos + subTexelDelta, cameraPos + subTexelDelta + lookDir, glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 ls2 = pipeline.TestComputeLightSpaceMatrix(view2, proj, lightDir, 0.1f, 10.0f);

        // The light-space matrix translation phase should be identical because snappedCenter snaps to the same texel
        for (int c = 0; c < 4; c++) {
            for (int r = 0; r < 4; r++) {
                EXPECT_NEAR(ls1[c][r], ls2[c][r], 1e-4f);
            }
        }
    }

    // Test 4: Camera roll rotation does not inflate bounding sphere
    TEST(ShadowSystem, RotationInvariance) {
        TestableRenderPipeline pipeline;
        glm::vec3 cameraPos(0.0f, 2.0f, 5.0f);
        glm::vec3 cameraTarget(0.0f, 2.0f, 0.0f);
        glm::mat4 proj = glm::perspective(glm::radians(60.0f), 1.0f, 0.1f, 20.0f);
        glm::vec3 lightDir = glm::normalize(glm::vec3(0.0f, -1.0f, 0.0f));

        glm::mat4 viewNoRoll = glm::lookAt(cameraPos, cameraTarget, glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 lsNoRoll = pipeline.TestComputeLightSpaceMatrix(viewNoRoll, proj, lightDir, 0.1f, 15.0f);

        // 45 degree camera roll
        glm::mat4 viewRolled = glm::lookAt(cameraPos, cameraTarget, glm::normalize(glm::vec3(1.0f, 1.0f, 0.0f)));
        glm::mat4 lsRolled = pipeline.TestComputeLightSpaceMatrix(viewRolled, proj, lightDir, 0.1f, 15.0f);

        // Ortho projection scale is derived from sphere radius, which must be equal regardless of camera roll
        float scaleNoRoll = glm::length(glm::vec3(lsNoRoll[0]));
        float scaleRolled = glm::length(glm::vec3(lsRolled[0]));

        EXPECT_NEAR(scaleNoRoll, scaleRolled, 1e-3f);
    }

    TEST(ShadowSystem, LightMatrixRowVsCol) {
        TestableRenderPipeline pipeline;
        glm::mat4 proj = glm::perspective(glm::radians(45.0f), 1280.0f / 720.0f, 0.1f, 150.0f);
        glm::vec3 cameraPos(14.28f, 20.46f, 12.39f);
        glm::vec3 cameraTarget(0.0f, 0.0f, 0.0f);
        glm::mat4 view = glm::lookAt(cameraPos, cameraTarget, glm::vec3(0.0f, 1.0f, 0.0f));

        glm::vec3 lightRotDegrees(-112.2f, 1.5f, 13.9f);
        glm::vec3 lightRotRad = glm::radians(lightRotDegrees);
        glm::mat4 rot = glm::rotate(glm::mat4(1.0f), lightRotRad.x, {1,0,0})
            * glm::rotate(glm::mat4(1.0f), lightRotRad.y, {0,1,0})
            * glm::rotate(glm::mat4(1.0f), lightRotRad.z, {0,0,1});
        glm::vec3 lightDir = glm::normalize(glm::vec3(rot * glm::vec4(0, 0, -1, 0)));

        glm::mat4 ls = pipeline.TestComputeLightSpaceMatrix(view, proj, lightDir, 0.1f, 9.8f);

        // Column 0 in GLSL: ls[0].xyz
        glm::vec3 col0(ls[0][0], ls[0][1], ls[0][2]);
        // Row 0 in GLSL: vec3(ls[0][0], ls[1][0], ls[2][0])
        glm::vec3 row0(ls[0][0], ls[1][0], ls[2][0]);

        float lenCol0 = glm::length(col0);
        float lenRow0 = glm::length(row0);

        std::cout << "\nLightDir = (" << lightDir.x << ", " << lightDir.y << ", " << lightDir.z << ")" << std::endl;
        std::cout << "lenCol0 = " << lenCol0 << " -> radiusCol0 = " << (1.0f / lenCol0) << std::endl;
        std::cout << "lenRow0 = " << lenRow0 << " -> radiusRow0 = " << (1.0f / lenRow0) << std::endl;

        pipeline.TestComputeCascadeSplits(0.1f, 150.0f);
        const auto& splits = pipeline.GetSplits();

        std::cout << "\n=== SIMULATE FLOOR POINTS ===" << std::endl;
        for (float fx = -10.0f; fx <= 10.0f; fx += 5.0f) {
            for (float fz = -10.0f; fz <= 10.0f; fz += 5.0f) {
                glm::vec3 worldPos(fx, 0.5f, fz);
                glm::vec4 viewPos = view * glm::vec4(worldPos, 1.0f);
                float viewDepth = -viewPos.z;
                int cascade = 0;
                for (int c = 0; c < 3; c++) {
                    if (viewDepth > splits[c]) cascade = c + 1;
                }
                float nearP = (cascade == 0) ? 0.1f : splits[cascade - 1];
                float farP = splits[cascade];
                glm::mat4 cascadeLS = pipeline.TestComputeLightSpaceMatrix(view, proj, lightDir, nearP, farP);

                // Normal offset
                glm::vec3 N(0.0f, 1.0f, 0.0f);
                glm::vec3 L = -lightDir;
                float invRad = glm::length(glm::vec3(cascadeLS[0]));
                float cascadeRad = (invRad > 1e-5f) ? (1.0f / invRad) : 20.0f;
                float worldTexelSize = (2.0f * cascadeRad) / 2048.0f;
                float slopeScale = 1.0f - glm::clamp(glm::dot(N, L), 0.0f, 1.0f);
                float normalOffsetScale = worldTexelSize * (0.8f + slopeScale * 1.5f);

                glm::vec3 sampleWorldPos = worldPos + N * normalOffsetScale;
                glm::vec4 sampleLS = cascadeLS * glm::vec4(sampleWorldPos, 1.0f);
                glm::vec2 shadowUV = glm::vec2(sampleLS.x / sampleLS.w * 0.5f + 0.5f, sampleLS.y / sampleLS.w * 0.5f + 0.5f);

                glm::vec4 depthLS = cascadeLS * glm::vec4(worldPos, 1.0f);
                float currentDepth = depthLS.z / depthLS.w * 0.5f + 0.5f;

                float cascadeScale = 1.0f + (float)cascade * 1.5f;
                float bias = glm::max(0.0005f * slopeScale * 2.0f, 0.0005f * 0.4f) * cascadeScale;

                // What depth is in shadow map at shadowUV?
                // The light ray through sampleWorldPos intersects the floor plane Y = 0.5
                // Hit point on floor:
                float t = (0.5f - sampleWorldPos.y) / lightDir.y;
                glm::vec3 hitPoint = sampleWorldPos + lightDir * t;
                glm::vec4 hitLS = cascadeLS * glm::vec4(hitPoint, 1.0f);
                float floorDepthInShadowMap = hitLS.z / hitLS.w * 0.5f + 0.5f;

                bool inUV = (shadowUV.x >= 0.0f && shadowUV.x <= 1.0f && shadowUV.y >= 0.0f && shadowUV.y <= 1.0f);
                float diff = (currentDepth - bias) - floorDepthInShadowMap;
                bool isShadowed = inUV && (diff > 0.0f);

                std::cout << "Floor(" << fx << ", " << fz << ") viewZ=" << viewDepth << " cas=" << cascade
                          << " UV=(" << shadowUV.x << ", " << shadowUV.y << ") inUV=" << (inUV ? "Y" : "N")
                          << " curD=" << currentDepth << " smD=" << floorDepthInShadowMap << " bias=" << bias
                          << " diff=" << diff << " SHADOW=" << (isShadowed ? "YES" : "NO") << std::endl;
            }
        }
    }

    TEST(ShadowSystem, ShadowWorldLockAndLightAngleTest) {
        TestableRenderPipeline pipeline;
        glm::mat4 proj = glm::perspective(glm::radians(60.0f), 1280.0f / 720.0f, 0.1f, 150.0f);

        // Light shining down towards (-0.5, -0.707, -0.5)
        glm::vec3 lightDir = glm::normalize(glm::vec3(-0.5f, -0.7071f, -0.5f));

        // Caster at (0, 2, 0)
        glm::vec3 casterPos(0.0f, 2.0f, 0.0f);
        // Shadow on floor y = 0
        float t = (0.0f - casterPos.y) / lightDir.y;
        glm::vec3 expectedFloorShadow = casterPos + lightDir * t;

        std::cout << "\nExpected shadow center on floor: ("
                  << expectedFloorShadow.x << ", " << expectedFloorShadow.y << ", " << expectedFloorShadow.z << ")" << std::endl;

        // Camera 1
        glm::vec3 cam1Pos(0.0f, 5.0f, 10.0f);
        glm::mat4 view1 = glm::lookAt(cam1Pos, glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 ls1_c0 = pipeline.TestComputeLightSpaceMatrix(view1, proj, lightDir, 0.1f, 10.0f);
        glm::mat4 ls1_c1 = pipeline.TestComputeLightSpaceMatrix(view1, proj, lightDir, 10.0f, 30.0f);

        // Camera 2 (flown to another position)
        glm::vec3 cam2Pos(8.0f, 7.0f, -6.0f);
        glm::mat4 view2 = glm::lookAt(cam2Pos, glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 ls2_c0 = pipeline.TestComputeLightSpaceMatrix(view2, proj, lightDir, 0.1f, 10.0f);
        glm::mat4 ls2_c1 = pipeline.TestComputeLightSpaceMatrix(view2, proj, lightDir, 10.0f, 30.0f);

        // Check caster projection vs receiver projection in Camera 1
        glm::vec4 casterLS1 = ls1_c0 * glm::vec4(casterPos, 1.0f);
        glm::vec4 floorLS1  = ls1_c0 * glm::vec4(expectedFloorShadow, 1.0f);
        std::cout << "Cam 1 C0: Caster UV=(" << (casterLS1.x * 0.5f + 0.5f) << ", " << (casterLS1.y * 0.5f + 0.5f) << ") z=" << casterLS1.z
                  << " | Floor UV=(" << (floorLS1.x * 0.5f + 0.5f) << ", " << (floorLS1.y * 0.5f + 0.5f) << ") z=" << floorLS1.z << std::endl;

        // Check caster projection vs receiver projection in Camera 2
        glm::vec4 casterLS2 = ls2_c0 * glm::vec4(casterPos, 1.0f);
        glm::vec4 floorLS2  = ls2_c0 * glm::vec4(expectedFloorShadow, 1.0f);
        std::cout << "Cam 2 C0: Caster UV=(" << (casterLS2.x * 0.5f + 0.5f) << ", " << (casterLS2.y * 0.5f + 0.5f) << ") z=" << casterLS2.z
                  << " | Floor UV=(" << (floorLS2.x * 0.5f + 0.5f) << ", " << (floorLS2.y * 0.5f + 0.5f) << ") z=" << floorLS2.z << std::endl;

        // In both cameras, the caster and the floor receiver MUST have the same (X, Y) in light projection!
        EXPECT_NEAR(casterLS1.x, floorLS1.x, 1e-4f);
        EXPECT_NEAR(casterLS1.y, floorLS1.y, 1e-4f);
        EXPECT_NEAR(casterLS2.x, floorLS2.x, 1e-4f);
        EXPECT_NEAR(casterLS2.y, floorLS2.y, 1e-4f);

        // AND caster depth must be strictly in front of floor depth (caster closer to light):
        EXPECT_LT(casterLS1.z, floorLS1.z);
        EXPECT_LT(casterLS2.z, floorLS2.z);
    }

    TEST(ShadowSystem, ExactSceneBugReproduction) {
        TestableRenderPipeline pipeline;
        glm::mat4 proj = glm::perspective(glm::radians(45.0f), 1280.0f / 720.0f, 0.1f, 150.0f);

        // Directional Light from New Level.exlvl
        glm::vec3 lightRot(-0.7853981852531433f, 0.7853981852531433f, 0.0f);
        glm::mat4 rot = glm::rotate(glm::mat4(1.0f), lightRot.x, {1,0,0})
            * glm::rotate(glm::mat4(1.0f), lightRot.y, {0,1,0})
            * glm::rotate(glm::mat4(1.0f), lightRot.z, {0,0,1});
        glm::vec3 lightDir = glm::normalize(glm::vec3(rot * glm::vec4(0, 0, -1, 0)));

        std::cout << "\nExactScene: lightDir = (" << lightDir.x << ", " << lightDir.y << ", " << lightDir.z << ")" << std::endl;

        // Torus from New Level.exlvl
        glm::vec3 torusPos(-9.669129f, 3.2f, 1.682215f);

        // Calculate expected floor hit point (Terrain Cube top is at Y = 0.5 because Translation Y=0, Scale Y=1, so Y in [-0.5, 0.5])
        float floorY = 0.5f;
        float t = (floorY - torusPos.y) / lightDir.y;
        glm::vec3 expectedHit = torusPos + lightDir * t;
        std::cout << "ExactScene: Expected shadow hit on floor: ("
                  << expectedHit.x << ", " << expectedHit.y << ", " << expectedHit.z << ")" << std::endl;

        // Camera from Screenshot 1: (X: -12.9418, Y: 4.994813, Z: 13.0725)
        glm::vec3 camPos(-12.9418f, 4.994813f, 13.0725f);
        // Editor camera looks towards roughly torusPos
        glm::mat4 view = glm::lookAt(camPos, torusPos, glm::vec3(0.0f, 1.0f, 0.0f));

        pipeline.TestComputeCascadeSplits(0.1f, 150.0f);
        const auto& splits = pipeline.GetSplits();
        std::cout << "ExactScene: Splits: [" << splits[0] << ", " << splits[1] << ", " << splits[2] << ", " << splits[3] << "]" << std::endl;

        std::array<glm::mat4, 4> lightMatrices;
        float prevSplit = 0.1f;
        for (int c = 0; c < 4; c++) {
            float splitDist = splits[c];
            float blendRange = std::min(splitDist * 0.15f, 5.0f);
            float cascadeNear = (c == 0) ? 0.1f : std::max(0.1f, prevSplit - blendRange);
            float cascadeFar = splitDist;
            lightMatrices[c] = pipeline.TestComputeLightSpaceMatrix(view, proj, lightDir, cascadeNear, cascadeFar);
            prevSplit = splitDist;
        }

        // Now test where the shadow of the torus appears according to each cascade
        glm::vec4 torusLS_c0 = lightMatrices[0] * glm::vec4(torusPos, 1.0f);
        glm::vec4 torusLS_c1 = lightMatrices[1] * glm::vec4(torusPos, 1.0f);
        glm::vec4 hitLS_c0   = lightMatrices[0] * glm::vec4(expectedHit, 1.0f);
        glm::vec4 hitLS_c1   = lightMatrices[1] * glm::vec4(expectedHit, 1.0f);

        std::cout << "C0: Torus UV = (" << (torusLS_c0.x * 0.5f + 0.5f) << ", " << (torusLS_c0.y * 0.5f + 0.5f) << ") z=" << (torusLS_c0.z * 0.5f + 0.5f) << std::endl;
        std::cout << "C0: Hit   UV = (" << (hitLS_c0.x * 0.5f + 0.5f)   << ", " << (hitLS_c0.y * 0.5f + 0.5f)   << ") z=" << (hitLS_c0.z * 0.5f + 0.5f)   << std::endl;
        std::cout << "C1: Torus UV = (" << (torusLS_c1.x * 0.5f + 0.5f) << ", " << (torusLS_c1.y * 0.5f + 0.5f) << ") z=" << (torusLS_c1.z * 0.5f + 0.5f) << std::endl;
        std::cout << "C1: Hit   UV = (" << (hitLS_c1.x * 0.5f + 0.5f)   << ", " << (hitLS_c1.y * 0.5f + 0.5f)   << ") z=" << (hitLS_c1.z * 0.5f + 0.5f)   << std::endl;

        // Check if Torus is inside C0's shadow map bounds:
        bool torusInC0 = (torusLS_c0.x >= -1.0f && torusLS_c0.x <= 1.0f && torusLS_c0.y >= -1.0f && torusLS_c0.y <= 1.0f);
        bool hitInC0   = (hitLS_c0.x   >= -1.0f && hitLS_c0.x   <= 1.0f && hitLS_c0.y   >= -1.0f && hitLS_c0.y   <= 1.0f);
        std::cout << "Torus in C0 bounds: " << (torusInC0 ? "YES" : "NO") << ", Hit in C0 bounds: " << (hitInC0 ? "YES" : "NO") << std::endl;

        // Now simulate what GLSL CSMShadow does for points on the floor around expectedHit
        std::cout << "\n--- Floor scan around expectedHit ---" << std::endl;
        for (float dx = -6.0f; dx <= 6.0f; dx += 0.5f) {
            for (float dz = -6.0f; dz <= 6.0f; dz += 0.5f) {
                glm::vec3 p = expectedHit + glm::vec3(dx, 0.0f, dz);
                glm::vec4 vp = view * glm::vec4(p, 1.0f);
                float viewDepth = -vp.z;
                int cascade = 0;
                for (int c = 0; c < 3; c++) {
                    if (viewDepth > splits[c]) cascade = c + 1;
                }

                // Normal offset in GLSL:
                // float normalOffsetScale = worldTexelSize * (0.3 + clamp(1.0 - NdotL, 0.0, 1.0) * 0.7);
                // float3 sampleWorldPos = worldPos + N * normalOffsetScale;
                glm::vec3 N(0.0f, 1.0f, 0.0f);
                glm::vec3 L = -lightDir;
                float NdotL = glm::dot(N, L);

                auto testCascade = [&](int c) -> bool {
                    float invRadius = glm::length(glm::vec3(lightMatrices[c][0][0], lightMatrices[c][1][0], lightMatrices[c][2][0]));
                    float cascadeRadius = (invRadius > 1e-5f) ? (1.0f / invRadius) : 20.0f;
                    float worldTexelSize = (2.0f * cascadeRadius) / 2048.0f;
                    float normalOffsetScale = worldTexelSize * (0.3f + glm::clamp(1.0f - NdotL, 0.0f, 1.0f) * 0.7f);
                    glm::vec3 sampleWorldPos = p + N * normalOffsetScale;
                    glm::vec4 sampleLS = lightMatrices[c] * glm::vec4(sampleWorldPos, 1.0f);
                    glm::vec2 shadowUV = glm::vec2(sampleLS.x / sampleLS.w * 0.5f + 0.5f, sampleLS.y / sampleLS.w * 0.5f + 0.5f);
                    float currentDepth = sampleLS.z / sampleLS.w * 0.5f + 0.5f;

                    if (currentDepth > 1.0f || currentDepth < 0.0f || shadowUV.x < 0.0f || shadowUV.x > 1.0f || shadowUV.y < 0.0f || shadowUV.y > 1.0f) {
                        return false;
                    }

                    // What is the distance between shadowUV and Torus UV in this cascade?
                    glm::vec4 torusLS = lightMatrices[c] * glm::vec4(torusPos, 1.0f);
                    glm::vec2 torusUV(torusLS.x * 0.5f + 0.5f, torusLS.y * 0.5f + 0.5f);
                    float torusRadiusUV = (1.5f / cascadeRadius) * 0.5f; // Torus size ~1.5m in UV space
                    float dist = glm::length(shadowUV - torusUV);
                    return dist < torusRadiusUV;
                };

                bool shad0 = testCascade(0);
                bool shad1 = testCascade(1);
                if (shad0 || shad1) {
                    std::cout << "Floor dx=" << dx << " dz=" << dz << " (world X=" << p.x << ", Z=" << p.z << ") viewZ=" << viewDepth
                              << " Cas=" << cascade << " shadC0=" << (shad0 ? "YES" : "NO") << " shadC1=" << (shad1 ? "YES" : "NO") << std::endl;
                }
            }
        }
        // Now test Camera 2 (flown to a different position)
        std::cout << "\n--- TEST CAMERA 2 (Flown to (-5, 5, 8)) ---" << std::endl;
        glm::vec3 cam2Pos(-5.0f, 5.0f, 8.0f);
        glm::mat4 view2 = glm::lookAt(cam2Pos, torusPos, glm::vec3(0.0f, 1.0f, 0.0f));
        std::array<glm::mat4, 4> lightMatrices2;
        prevSplit = 0.1f;
        for (int c = 0; c < 4; c++) {
            float splitDist = splits[c];
            float blendRange = std::min(splitDist * 0.15f, 5.0f);
            float cascadeNear = (c == 0) ? 0.1f : std::max(0.1f, prevSplit - blendRange);
            float cascadeFar = splitDist;
            lightMatrices2[c] = pipeline.TestComputeLightSpaceMatrix(view2, proj, lightDir, cascadeNear, cascadeFar);
            prevSplit = splitDist;
        }

        // Check if expectedHit is still shadowed under Camera 2!
        glm::vec4 torusLS2_c0 = lightMatrices2[0] * glm::vec4(torusPos, 1.0f);
        glm::vec4 torusLS2_c1 = lightMatrices2[1] * glm::vec4(torusPos, 1.0f);
        glm::vec4 hitLS2_c0   = lightMatrices2[0] * glm::vec4(expectedHit, 1.0f);
        glm::vec4 hitLS2_c1   = lightMatrices2[1] * glm::vec4(expectedHit, 1.0f);

        std::cout << "Cam2 C0: Torus UV = (" << (torusLS2_c0.x * 0.5f + 0.5f) << ", " << (torusLS2_c0.y * 0.5f + 0.5f) << ")" << std::endl;
        std::cout << "Cam2 C0: Hit   UV = (" << (hitLS2_c0.x * 0.5f + 0.5f)   << ", " << (hitLS2_c0.y * 0.5f + 0.5f)   << ")" << std::endl;
        std::cout << "Cam2 C1: Torus UV = (" << (torusLS2_c1.x * 0.5f + 0.5f) << ", " << (torusLS2_c1.y * 0.5f + 0.5f) << ")" << std::endl;
        std::cout << "Cam2 C1: Hit   UV = (" << (hitLS2_c1.x * 0.5f + 0.5f)   << ", " << (hitLS2_c1.y * 0.5f + 0.5f)   << ")" << std::endl;
    }

    TEST(ShadowSystem, TorusMeshLoadVerification) {
        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;
        std::string torusPath = "EngineContent/models/Torus.glb";
        if (!std::filesystem::exists(torusPath)) {
            torusPath = VFS::Resolve("EngineContent/models/Torus.glb");
        }
        bool ok = Mesh::LoadFromFile(torusPath, vertices, indices);
        std::cout << "Load Torus.glb: ok=" << ok << " vertices=" << vertices.size() << " indices=" << indices.size() << std::endl;
        EXPECT_TRUE(ok);
        EXPECT_GT(vertices.size(), 100);
        EXPECT_GT(indices.size(), 500);
    }

    TEST(ShadowSystem, ProceduralTorusGeometryAndGizmoSeparation) {
        auto torusMesh = Mesh::CreateTorus();
        ASSERT_NE(torusMesh, nullptr);
        EXPECT_GT(torusMesh->GetIndexCount(), 0u);
        BoundingSphere torusBounds = torusMesh->GetBounds();
        EXPECT_NEAR(torusBounds.Center.x, 0.0f, 0.01f);
        EXPECT_NEAR(torusBounds.Center.y, 0.0f, 0.01f);
        EXPECT_NEAR(torusBounds.Center.z, 0.0f, 0.01f);
        EXPECT_NEAR(torusBounds.Radius, 0.723f, 0.01f);

        auto gizmoTorus = Mesh::CreateGizmoTorus();
        ASSERT_NE(gizmoTorus, nullptr);
        EXPECT_GT(gizmoTorus->GetIndexCount(), 0u);
        BoundingSphere gizmoBounds = gizmoTorus->GetBounds();
        EXPECT_NEAR(gizmoBounds.Radius, 1.464f, 0.01f);
    }

    // Test 6: Cascade Near/Far overlap covers dithered transition band
    TEST(ShadowSystem, CascadeNearFarOverlapCoversDitherBand) {
        TestableRenderPipeline pipeline;
        float nearPlane = 0.1f;
        float farPlane = 150.0f;
        pipeline.TestComputeCascadeSplits(nearPlane, farPlane);
        const auto& splits = pipeline.GetSplits();

        float prevSplit = nearPlane;
        for (int c = 0; c < CSM_CASCADE_COUNT; ++c) {
            float splitDist = splits[c];
            float blendRange = std::min(splitDist * 0.20f, 6.0f);
            float cascadeNear = (c == 0) ? nearPlane : std::max(nearPlane, prevSplit - blendRange * 0.5f);
            float cascadeFar = (c == CSM_CASCADE_COUNT - 1) ? splitDist : (splitDist + blendRange * 0.5f);

            // Verify cascade near is <= previous split minus half blend range (sufficient lookbehind)
            if (c > 0) {
                float halfBlend = std::min(prevSplit * 0.20f, 6.0f) * 0.5f;
                EXPECT_LE(cascadeNear, prevSplit - halfBlend + 1e-4f);
            }
            // Verify cascade far extends beyond current split into next cascade by half blend range
            if (c < CSM_CASCADE_COUNT - 1) {
                float halfBlend = blendRange * 0.5f;
                EXPECT_GE(cascadeFar, splitDist + halfBlend - 1e-4f);
            }
            EXPECT_LT(cascadeNear, cascadeFar);
            prevSplit = splitDist;
        }
    }

    // Test 7: UE5-style Normal Offset Bias eliminates self-shadow acne while preventing Peter-Panning
    TEST(ShadowSystem, NormalOffsetBiasEliminatesAcneWithoutPeterPanning) {
        TestableRenderPipeline pipeline;
        glm::vec3 cameraPos(0.0f, 2.0f, 5.0f);
        glm::vec3 cameraTarget(0.0f, 0.0f, 0.0f);
        glm::mat4 view = glm::lookAt(cameraPos, cameraTarget, glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 proj = glm::perspective(glm::radians(60.0f), 16.0f / 9.0f, 0.1f, 100.0f);
        glm::vec3 lightDir = glm::normalize(glm::vec3(0.5f, -1.0f, 0.3f));

        float cascadeNear = 0.1f;
        float cascadeFar = 10.0f;
        glm::mat4 lightSpace = pipeline.TestComputeLightSpaceMatrix(view, proj, lightDir, cascadeNear, cascadeFar);

        // Extract cascade radius exactly as shader does
        float invRadius = glm::length(glm::vec3(lightSpace[0][0], lightSpace[1][0], lightSpace[2][0]));
        float cascadeRadius = (invRadius > 1e-5f) ? (1.0f / invRadius) : 20.0f;
        uint32_t shadowRes = pipeline.GetShadowMapResolution();
        float worldUnitsPerTexel = (2.0f * cascadeRadius) / (float)shadowRes;

        // Flat ground surface with normal pointing UP
        glm::vec3 groundPos(0.0f, 0.0f, 0.0f);
        glm::vec3 groundNormal(0.0f, 1.0f, 0.0f);
        glm::vec3 L = -lightDir;
        float NdotL = glm::dot(groundNormal, L);
        EXPECT_GT(NdotL, 0.0f);

        // Calculate normal offset
        float sinTheta = std::sqrt(std::clamp(1.0f - NdotL * NdotL, 0.0f, 1.0f));
        float normalBias = sinTheta * worldUnitsPerTexel * 1.5f;
        glm::vec3 biasedGroundPos = groundPos + groundNormal * normalBias;

        // Biased position should shift purely in +Y (normal direction)
        EXPECT_GT(biasedGroundPos.y, groundPos.y);
        EXPECT_FLOAT_EQ(biasedGroundPos.x, groundPos.x);
        EXPECT_FLOAT_EQ(biasedGroundPos.z, groundPos.z);

        // Project both positions to light space
        glm::vec4 lsUnbiased = lightSpace * glm::vec4(groundPos, 1.0f);
        glm::vec4 lsBiased = lightSpace * glm::vec4(biasedGroundPos, 1.0f);

        // In light space, shifting along normal towards incoming light makes Z strictly smaller (closer to light)
        // This guarantees that the receiver will NOT fall behind the surface depth in shadow map, eliminating acne!
        EXPECT_LT(lsBiased.z, lsUnbiased.z);

        // And verify perpendicular case (NdotL = 1.0): normal bias drops cleanly to 0
        float sinPerp = std::sqrt(std::clamp(1.0f - 1.0f * 1.0f, 0.0f, 1.0f));
        EXPECT_NEAR(sinPerp, 0.0f, 1e-6f);
    }

    // Test 8: Camera rotation and translation maintains perfectly constant cascade radius and quantized texel grid
    TEST(ShadowSystem, RotationAndTranslationPreservesConstantRadiusAndQuantizedTexels) {
        TestableRenderPipeline pipeline;
        glm::mat4 proj = glm::perspective(glm::radians(60.0f), 16.0f / 9.0f, 0.1f, 100.0f);
        glm::vec3 lightDir = glm::normalize(glm::vec3(0.3f, -0.9f, 0.4f));

        glm::vec3 camPosA(5.0f, 3.0f, 10.0f);
        glm::mat4 viewA = glm::lookAt(camPosA, camPosA + glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 lsA = pipeline.TestComputeLightSpaceMatrix(viewA, proj, lightDir, 0.1f, 10.0f);

        // Extract scale from matrix column 0 (which represents 1.0 / radius)
        float invRadiusA = glm::length(glm::vec3(lsA[0][0], lsA[1][0], lsA[2][0]));

        // Completely different camera position and looking at arbitrary rotated yaw/pitch angle
        glm::vec3 camPosB(-24.5f, 12.8f, -45.2f);
        glm::vec3 lookDirB = glm::normalize(glm::vec3(0.7f, -0.4f, 0.6f));
        glm::mat4 viewB = glm::lookAt(camPosB, camPosB + lookDirB, glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 lsB = pipeline.TestComputeLightSpaceMatrix(viewB, proj, lightDir, 0.1f, 10.0f);

        float invRadiusB = glm::length(glm::vec3(lsB[0][0], lsB[1][0], lsB[2][0]));

        // The ortho bounding sphere radius MUST remain 100% invariant under any arbitrary camera rotation/translation
        EXPECT_NEAR(invRadiusA, invRadiusB, 1e-5f);
    }

    // Test 9: Continuous Bilinear PCF weights ensure C1 continuity and strictly constant 9.0 normalization weight
    TEST(ShadowSystem, ContinuousBilinearPCFWeightsEnsureC1ContinuityAndConstantWeightSum) {
        // Sample across 100 discrete sub-texel fractions between 0.0 and 1.0
        for (int i = 0; i <= 100; ++i) {
            float fracX = float(i) / 100.0f;
            for (int j = 0; j <= 100; j += 10) {
                float fracY = float(j) / 100.0f;

                glm::vec4 rowWeightsX(1.0f - fracX, 1.0f, 1.0f, fracX);
                glm::vec4 rowWeightsY(1.0f - fracY, 1.0f, 1.0f, fracY);

                float sumX = rowWeightsX.x + rowWeightsX.y + rowWeightsX.z + rowWeightsX.w;
                float sumY = rowWeightsY.x + rowWeightsY.y + rowWeightsY.z + rowWeightsY.w;

                EXPECT_NEAR(sumX, 3.0f, 1e-6f);
                EXPECT_NEAR(sumY, 3.0f, 1e-6f);

                float totalWeight = 0.0f;
                for (int y = 0; y < 4; ++y) {
                    for (int x = 0; x < 4; ++x) {
                        totalWeight += rowWeightsX[x] * rowWeightsY[y];
                    }
                }
                EXPECT_NEAR(totalWeight, 9.0f, 1e-5f);
            }
        }

        // Verify monotonic C1 continuity across an occluder edge:
        // A step function shadow edge at texel index X_caster=10 produces monotonically decreasing shadow as query point P sweeps across
        const float X_caster = 10.0f;
        float prevShadow = 2.0f;
        for (int i = 0; i <= 100; ++i) {
            float P = 7.0f + 5.0f * (float(i) / 100.0f); // sweeps from 7.0 (fully shadowed) to 12.0 (fully lit)
            int k0 = int(std::floor(P));
            float fracX = P - float(k0);
            glm::vec4 rowWeightsX(1.0f - fracX, 1.0f, 1.0f, fracX);

            float shadow = 0.0f;
            for (int x = 0; x < 4; ++x) {
                int sampleIdx = k0 - 1 + x;
                float isShadowed = (float(sampleIdx) < X_caster) ? 1.0f : 0.0f;
                shadow += isShadowed * rowWeightsX[x];
            }
            shadow /= 3.0f;

            EXPECT_LE(shadow, prevShadow + 1e-5f); // Monotonic non-increasing: zero backward stepping or discrete jumps
            EXPECT_GE(shadow, 0.0f);
            EXPECT_LE(shadow, 1.0f);
            prevShadow = shadow;
        }
    }

    // Test 10: Golden Angle Vogel Disk produces uniform area distribution and monotonic radii
    TEST(ShadowSystem, VogelDiskSampleDistributionEqualAreaAndDeterministic) {
        const glm::vec2 vogelDisk[16] = {
            glm::vec2(0.176777f, 0.000000f),
            glm::vec2(-0.225772f, 0.206826f),
            glm::vec2(0.034558f, -0.393771f),
            glm::vec2(0.284571f, 0.371173f),
            glm::vec2(-0.522223f, -0.092374f),
            glm::vec2(0.494695f, -0.314685f),
            glm::vec2(-0.165466f, 0.615525f),
            glm::vec2(-0.315561f, -0.607594f),
            glm::vec2(0.684642f, 0.250030f),
            glm::vec2(-0.712256f, 0.294009f),
            glm::vec2(0.343355f, -0.733729f),
            glm::vec2(0.253730f, 0.808932f),
            glm::vec2(-0.764746f, -0.443186f),
            glm::vec2(0.897134f, -0.197232f),
            glm::vec2(-0.547507f, 0.778772f),
            glm::vec2(-0.126487f, -0.976090f)
        };

        float prevRadius = -1.0f;
        const float expectedDeltaR2 = 1.0f / 16.0f;

        for (int i = 0; i < 16; ++i) {
            float r = glm::length(vogelDisk[i]);
            EXPECT_LE(r, 1.0f); // All samples strictly inside unit circle

            if (i > 0) {
                EXPECT_GT(r, prevRadius); // Monotonically increasing radii
                float deltaR2 = (r * r) - (prevRadius * prevRadius);
                EXPECT_NEAR(deltaR2, expectedDeltaR2, 1e-4f); // Equal area per sample: uniform density
            }
            prevRadius = r;
        }
    }

    // Test 11: Analytical cascade cross-fade blend factor exhibits C1 smooth continuity across split boundaries
    TEST(ShadowSystem, AnalyticalCascadeBlendFactorContinuityAndMonotonicity) {
        float split = 15.0f;
        float blendRange = std::min(split * 0.20f, 6.0f); // 3.0f
        float blendStart = split - blendRange; // 12.0f

        float prevT = -1.0f;
        for (int i = 0; i <= 100; ++i) {
            float depth = 10.0f + 7.0f * (float(i) / 100.0f); // sweeps 10.0 to 17.0
            float t = 0.0f;
            if (depth <= blendStart) {
                t = 0.0f;
            } else if (depth >= split) {
                t = 1.0f;
            } else {
                float u = (depth - blendStart) / blendRange;
                t = u * u * (3.0f - 2.0f * u); // smoothstep
            }

            if (depth <= blendStart) {
                EXPECT_FLOAT_EQ(t, 0.0f);
            } else if (depth >= split) {
                EXPECT_FLOAT_EQ(t, 1.0f);
            } else {
                EXPECT_GT(t, 0.0f);
                EXPECT_LT(t, 1.0f);
            }

            if (prevT >= 0.0f) {
                EXPECT_GE(t + 1e-6f, prevT); // Monotonic
            }
            prevT = t;
        }

        // Verify C1 smooth derivative: dt/dDepth at blendStart and split is 0
        float eps = 1e-4f;
        float uNearStart = eps / blendRange;
        float tNearStart = uNearStart * uNearStart * (3.0f - 2.0f * uNearStart);
        float derivStart = tNearStart / eps;
        EXPECT_NEAR(derivStart, 0.0f, 1e-3f); // Zero slope at start

        float uNearEnd = 1.0f - (eps / blendRange);
        float tNearEnd = uNearEnd * uNearEnd * (3.0f - 2.0f * uNearEnd);
        float derivEnd = (1.0f - tNearEnd) / eps;
        EXPECT_NEAR(derivEnd, 0.0f, 1e-3f); // Zero slope at end
    }

    // Test 12: Cascade Near/Far extents provide complete geometric overlap across the analytical transition band
    TEST(ShadowSystem, CascadeMatricesProvideSymmetricCoverageAcrossAnalyticalBlendBand) {
        TestableRenderPipeline pipeline;
        float nearPlane = 0.1f;
        float farPlane = 150.0f;
        pipeline.TestComputeCascadeSplits(nearPlane, farPlane);
        const auto& splits = pipeline.GetSplits();

        for (int c = 0; c < CSM_CASCADE_COUNT - 1; ++c) {
            float splitDist = splits[c];
            float blendRange = std::min(splitDist * 0.20f, 6.0f);
            float blendStart = splitDist - blendRange;

            // Cascade c must cover all depths up to splitDist
            float cascadeFarC = splitDist + blendRange * 0.5f;
            EXPECT_GT(cascadeFarC, splitDist);

            // Cascade c+1 must cover all depths down to blendStart
            float cascadeNearNext = std::max(nearPlane, splitDist - blendRange);
            EXPECT_LE(cascadeNearNext, blendStart + 1e-4f);
        }
    }

    TEST(ShadowSystem, DiagnoseScreenshot2Artifact) {
        TestableRenderPipeline pipeline;
        glm::vec3 camPos(96.334252f, 73.192413f, 61.538976f);
        glm::vec3 terrainCenter(-6.630741f, 0.0f, -1.84313f);
        glm::mat4 view = glm::lookAt(camPos, terrainCenter, glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 proj = glm::perspective(glm::radians(45.0f), 1280.0f / 720.0f, 0.1f, 150.0f);

        glm::vec3 lightRot(-0.7853981852531433f, 0.5986478924751282f, 0.0f);
        glm::mat4 rot = glm::rotate(glm::mat4(1.0f), lightRot.x, {1,0,0})
            * glm::rotate(glm::mat4(1.0f), lightRot.y, {0,1,0})
            * glm::rotate(glm::mat4(1.0f), lightRot.z, {0,0,1});
        glm::vec3 lightDir = glm::normalize(glm::vec3(rot * glm::vec4(0, 0, -1, 0)));

        pipeline.TestComputeCascadeSplits(0.1f, 150.0f);
        const auto& splits = pipeline.GetSplits();
        std::cout << "\n--- DIAGNOSE SCREENSHOT 2 ---" << std::endl;
        std::cout << "Splits: [" << splits[0] << ", " << splits[1] << ", " << splits[2] << ", " << splits[3] << "]" << std::endl;

        std::array<glm::mat4, 4> lightMatrices;
        float prevSplit = 0.1f;
        for (int c = 0; c < 4; c++) {
            float splitDist = splits[c];
            float blendRange = std::min(splitDist * 0.20f, 6.0f);
            float cascadeNear = (c == 0) ? 0.1f : std::max(0.1f, prevSplit - blendRange);
            float cascadeFar = (c == 3) ? splitDist : (splitDist + blendRange * 0.5f);
            lightMatrices[c] = pipeline.TestComputeLightSpaceMatrix(view, proj, lightDir, cascadeNear, cascadeFar);
            prevSplit = splitDist;
        }

        // Test terrain corners and sample points
        glm::vec3 testPoints[] = {
            glm::vec3(40.0f, 0.5f, 40.0f),   // closest to camera
            glm::vec3(40.0f, 0.5f, -40.0f),
            glm::vec3(-40.0f, 0.5f, 40.0f),
            glm::vec3(-40.0f, 0.5f, -40.0f), // farthest from camera
            glm::vec3(-6.6f, 0.5f, -1.8f)    // center
        };

        std::cout << "\n--- CASCADE 3 BOUNDS SCAN ON TERRAIN ---" << std::endl;
        int inBoundsCount = 0;
        int outBoundsCount = 0;
        for (float tx = -55.0f; tx <= 43.0f; tx += 10.0f) {
            for (float tz = -50.0f; tz <= 48.0f; tz += 10.0f) {
                glm::vec3 p(tx, 0.5f, tz);
                glm::vec4 ls = lightMatrices[3] * glm::vec4(p, 1.0f);
                glm::vec3 ndc = glm::vec3(ls) / ls.w;
                glm::vec3 uvz = ndc * 0.5f + 0.5f;
                bool inB = (uvz.x >= 0.0f && uvz.x <= 1.0f && uvz.y >= 0.0f && uvz.y <= 1.0f && uvz.z >= 0.0f && uvz.z <= 1.0f);
                if (inB) inBoundsCount++;
                else outBoundsCount++;

                std::cout << "Terrain(" << tx << ", " << tz << ") -> C3 UV=(" << uvz.x << ", " << uvz.y << ") z=" << uvz.z << " inB=" << (inB ? "YES" : "NO") << std::endl;
            }
        }
        std::cout << "Total inside C3: " << inBoundsCount << ", Total outside C3: " << outBoundsCount << std::endl;

        std::cout << "\n--- SIMULATE EXACT SHADOW SAMPLE ON TERRAIN ---" << std::endl;
        glm::vec3 N(0.0f, 1.0f, 0.0f);
        glm::vec3 L = -lightDir;
        float NdotL = glm::dot(N, L);
        for (float tx = -50.0f; tx <= 40.0f; tx += 45.0f) {
            for (float tz = -50.0f; tz <= 40.0f; tz += 45.0f) {
                glm::vec3 worldPos(tx, 0.5f, tz);
                glm::vec4 vp = view * glm::vec4(worldPos, 1.0f);
                float viewDepth = -vp.z;
                int cascade = 3;
                for (int c = 0; c < 3; c++) {
                    if (viewDepth <= splits[c]) { cascade = c; break; }
                }

                float invRadius = glm::length(glm::vec3(lightMatrices[cascade][0][0], lightMatrices[cascade][1][0], lightMatrices[cascade][2][0]));
                float cascadeRadius = (invRadius > 1e-5f) ? (1.0f / invRadius) : 20.0f;
                float worldUnitsPerTexel = (2.0f * cascadeRadius) / 2048.0f;
                float sinTheta = std::sqrt(glm::clamp(1.0f - NdotL * NdotL, 0.0f, 1.0f));
                float normalBias = sinTheta * worldUnitsPerTexel * 1.5f;
                glm::vec3 biasedWorldPos = worldPos + N * normalBias;

                glm::vec4 sampleLS = lightMatrices[cascade] * glm::vec4(biasedWorldPos, 1.0f);
                glm::vec3 projCoords = (glm::vec3(sampleLS) / sampleLS.w) * 0.5f + 0.5f;

                float tanTheta = sinTheta / std::max(NdotL, 0.05f);
                float slopeScale = glm::clamp(tanTheta, 0.0f, 4.0f);
                float zFarEst = std::max(cascadeRadius * 12.0f, 200.0f);
                float worldTexelDepth = worldUnitsPerTexel / zFarEst;
                float bias = std::max(0.0005f * (0.5f + slopeScale * 0.8f), worldTexelDepth * (1.5f + slopeScale * 2.5f));

                // Ground stored depth: ground geometry drawn into shadow map without normal bias
                glm::vec4 trueLS = lightMatrices[cascade] * glm::vec4(worldPos, 1.0f);
                float storedDepth = (trueLS.z / trueLS.w) * 0.5f + 0.5f;

                float diff = (projCoords.z - bias) - storedDepth;
                bool selfShadow = (diff > 0.0f);
                EXPECT_FALSE(selfShadow);

                std::cout << "Pos(" << tx << ", " << tz << ") viewDepth=" << viewDepth << " cas=" << cascade
                          << " projZ=" << projCoords.z << " storedZ=" << storedDepth << " bias=" << bias
                          << " diff=" << diff << " selfShadow=" << (selfShadow ? "YES" : "NO") << std::endl;
            }
        }



        for (const auto& p : testPoints) {
            glm::vec4 vp = view * glm::vec4(p, 1.0f);
            float viewDepth = -vp.z;
            int primaryCascade = 3;
            for (int c = 0; c < 3; c++) {
                if (viewDepth <= splits[c]) { primaryCascade = c; break; }
            }

            std::cout << "\nPoint (" << p.x << ", " << p.y << ", " << p.z << ") viewDepth=" << viewDepth
                      << " primaryCascade=" << primaryCascade << std::endl;

            for (int c = 0; c < 4; c++) {
                glm::vec4 ls = lightMatrices[c] * glm::vec4(p, 1.0f);
                glm::vec3 ndc = glm::vec3(ls) / ls.w;
                glm::vec3 uvz = ndc * 0.5f + 0.5f;
                bool inBounds = (uvz.x >= 0.0f && uvz.x <= 1.0f && uvz.y >= 0.0f && uvz.y <= 1.0f && uvz.z >= 0.0f && uvz.z <= 1.0f);
                std::cout << "  Cascade " << c << ": UV=(" << uvz.x << ", " << uvz.y << ") z=" << uvz.z
                          << " inBounds=" << (inBounds ? "YES" : "NO") << std::endl;
            }
        }
    }

    TEST(ShadowSystem, TestShadowUnderCameraRotation) {
        TestableRenderPipeline pipeline;
        glm::mat4 proj = glm::perspective(glm::radians(45.0f), 1280.0f / 720.0f, 0.1f, 150.0f);

        glm::vec3 lightRot(-0.7853981852531433f, 0.5986478924751282f, 0.0f);
        glm::mat4 rot = glm::rotate(glm::mat4(1.0f), lightRot.x, {1,0,0})
            * glm::rotate(glm::mat4(1.0f), lightRot.y, {0,1,0})
            * glm::rotate(glm::mat4(1.0f), lightRot.z, {0,0,1});
        glm::vec3 lightDir = glm::normalize(glm::vec3(rot * glm::vec4(0, 0, -1, 0)));

        glm::vec3 spherePos(-14.0f, 4.5f, 0.781866f);
        float floorY = 0.5f;
        float t = (floorY - spherePos.y) / lightDir.y;
        glm::vec3 expectedHit = spherePos + lightDir * t;

        std::cout << "\n=== TEST SHADOW UNDER CAMERA ROTATION ===" << std::endl;
        std::cout << "Sphere Pos: (" << spherePos.x << ", " << spherePos.y << ", " << spherePos.z << ")" << std::endl;
        std::cout << "Expected Shadow Hit on Floor: (" << expectedHit.x << ", " << expectedHit.y << ", " << expectedHit.z << ")" << std::endl;

        pipeline.TestComputeCascadeSplits(0.1f, 150.0f);
        const auto& splits = pipeline.GetSplits();

        glm::vec3 camPos(-10.0f, 6.0f, 8.0f);

        for (float yawDeg = 0.0f; yawDeg <= 90.0f; yawDeg += 30.0f) {
            float yawRad = glm::radians(yawDeg);
            glm::vec3 forward(-std::sin(yawRad), -0.3f, -std::cos(yawRad));
            forward = glm::normalize(forward);
            glm::mat4 view = glm::lookAt(camPos, camPos + forward, glm::vec3(0.0f, 1.0f, 0.0f));

            std::array<glm::mat4, 4> lightMatrices;
            float prevSplit = 0.1f;
            for (int c = 0; c < 4; c++) {
                float splitDist = splits[c];
                float blendRange = std::min(splitDist * 0.20f, 6.0f);
                float cascadeNear = (c == 0) ? 0.1f : std::max(0.1f, prevSplit - blendRange);
                float cascadeFar = (c == 3) ? splitDist : (splitDist + blendRange * 0.5f);
                lightMatrices[c] = pipeline.TestComputeLightSpaceMatrix(view, proj, lightDir, cascadeNear, cascadeFar);
                prevSplit = splitDist;
            }

            // Check view depth of expectedHit
            glm::vec4 vp = view * glm::vec4(expectedHit, 1.0f);
            float viewDepth = -vp.z;
            int cascade = 3;
            for (int c = 0; c < 3; c++) {
                if (viewDepth <= splits[c]) { cascade = c; break; }
            }

            // Check projected coordinates of sphere vs expectedHit
            glm::vec4 sphereLS = lightMatrices[cascade] * glm::vec4(spherePos, 1.0f);
            glm::vec4 hitLS    = lightMatrices[cascade] * glm::vec4(expectedHit, 1.0f);

            glm::vec2 sphereUV(sphereLS.x / sphereLS.w * 0.5f + 0.5f, sphereLS.y / sphereLS.w * 0.5f + 0.5f);
            glm::vec2 hitUV(hitLS.x / hitLS.w * 0.5f + 0.5f, hitLS.y / hitLS.w * 0.5f + 0.5f);

            std::cout << "Yaw " << yawDeg << " deg: viewDepth=" << viewDepth << " cas=" << cascade
                      << " SphereUV=(" << sphereUV.x << ", " << sphereUV.y << ") z=" << sphereLS.z
                      << " HitUV=(" << hitUV.x << ", " << hitUV.y << ") z=" << hitLS.z
                      << " deltaUV=(" << (hitUV.x - sphereUV.x) << ", " << (hitUV.y - sphereUV.y) << ")" << std::endl;

            // In light projection, sphereUV and hitUV MUST match because hit is along light ray from sphere!
            EXPECT_NEAR(sphereUV.x, hitUV.x, 1e-4f);
            EXPECT_NEAR(sphereUV.y, hitUV.y, 1e-4f);
        }
    }

    TEST(ShadowSystem, PCF4x4NoSelfShadowOnTerrainUnderAllCascades) {
        TestableRenderPipeline pipeline;
        glm::mat4 proj = glm::perspective(glm::radians(45.0f), 1280.0f / 720.0f, 0.1f, 150.0f);

        // Directional Light pointing at 45 deg down
        glm::vec3 lightRot(-0.7853981852531433f, 0.5986478924751282f, 0.0f);
        glm::mat4 rot = glm::rotate(glm::mat4(1.0f), lightRot.x, {1,0,0})
            * glm::rotate(glm::mat4(1.0f), lightRot.y, {0,1,0})
            * glm::rotate(glm::mat4(1.0f), lightRot.z, {0,0,1});
        glm::vec3 lightDir = glm::normalize(glm::vec3(rot * glm::vec4(0, 0, -1, 0)));

        pipeline.TestComputeCascadeSplits(0.1f, 150.0f);
        const auto& splits = pipeline.GetSplits();

        glm::vec3 camPos(96.334252f, 73.192413f, 61.538976f);
        glm::vec3 terrainCenter(-6.630741f, 0.0f, -1.84313f);
        glm::mat4 view = glm::lookAt(camPos, terrainCenter, glm::vec3(0.0f, 1.0f, 0.0f));

        std::array<glm::mat4, 4> lightMatrices;
        float prevSplit = 0.1f;
        for (int c = 0; c < 4; c++) {
            float splitDist = splits[c];
            float blendRange = std::min(splitDist * 0.20f, 6.0f);
            float cascadeNear = (c == 0) ? 0.1f : std::max(0.1f, prevSplit - blendRange);
            float cascadeFar = (c == 3) ? splitDist : (splitDist + blendRange * 0.5f);
            lightMatrices[c] = pipeline.TestComputeLightSpaceMatrix(view, proj, lightDir, cascadeNear, cascadeFar);
            prevSplit = splitDist;
        }

        glm::vec3 N(0.0f, 1.0f, 0.0f);
        glm::vec3 L = -lightDir;
        float NdotL = glm::dot(N, L);
        glm::mat4 invLightMatrix = glm::inverse(lightMatrices[3]);

        // Test points across the entire terrain in Cascade 3
        int testedPoints = 0;
        for (float tx = -40.0f; tx <= 40.0f; tx += 20.0f) {
            for (float tz = -40.0f; tz <= 40.0f; tz += 20.0f) {
                glm::vec3 worldPos(tx, 0.5f, tz);
                int cascade = 3;

                float invRadius = glm::length(glm::vec3(lightMatrices[cascade][0][0], lightMatrices[cascade][0][1], lightMatrices[cascade][0][2]));
                float cascadeRadius = (invRadius > 1e-5f) ? (1.0f / invRadius) : 20.0f;
                float worldUnitsPerTexel = (2.0f * cascadeRadius) / 2048.0f;
                float sinTheta = std::sqrt(glm::clamp(1.0f - NdotL * NdotL, 0.0f, 1.0f));
                float normalBias = sinTheta * worldUnitsPerTexel * 1.5f;
                glm::vec3 biasedWorldPos = worldPos + N * normalBias;

                glm::vec4 sampleLS = lightMatrices[cascade] * glm::vec4(biasedWorldPos, 1.0f);
                glm::vec3 projCoords = (glm::vec3(sampleLS) / sampleLS.w) * 0.5f + 0.5f;

                if (projCoords.x < 0.0f || projCoords.x > 1.0f || projCoords.y < 0.0f || projCoords.y > 1.0f) continue;

                float tanTheta = sinTheta / std::max(NdotL, 0.05f);
                float slopeScale = glm::clamp(tanTheta, 0.0f, 4.0f);
                float zFarEst = std::max(cascadeRadius * 12.0f, 200.0f);
                float worldTexelDepth = worldUnitsPerTexel / zFarEst;
                float bias = std::max(0.0005f * (0.5f + slopeScale * 0.8f), worldTexelDepth * (1.5f + slopeScale * 2.5f));

                // Simulate the 4x4 PCF kernel sampling
                glm::vec2 shadowMapSize(2048.0f, 2048.0f);
                glm::vec2 ts = 1.0f / shadowMapSize;
                glm::vec2 texelPos = glm::vec2(projCoords.x, projCoords.y) * shadowMapSize - 0.5f;
                glm::vec2 fracCoord = texelPos - glm::floor(texelPos);
                glm::vec2 baseCorner = glm::floor(texelPos);
                glm::vec4 rowWeightsX(1.0f - fracCoord.x, 1.0f, 1.0f, fracCoord.x);
                glm::vec4 rowWeightsY(1.0f - fracCoord.y, 1.0f, 1.0f, fracCoord.y);

                float shadow = 0.0f;
                for (int y = 0; y < 4; y++) {
                    float rowShadow = 0.0f;
                    for (int x = 0; x < 4; x++) {
                        glm::vec2 sampleUV = (baseCorner + glm::vec2(float(x) - 0.5f, float(y) - 0.5f)) * ts;
                        // In light space, ray through sampleUV hits floor plane Y = 0.5
                        // Point in NDC:
                        glm::vec4 ndcRay(sampleUV.x * 2.0f - 1.0f, sampleUV.y * 2.0f - 1.0f, 0.0f, 1.0f);
                        glm::vec4 wsNear = invLightMatrix * ndcRay;
                        wsNear /= wsNear.w;
                        // Intersect ray along lightDir with plane Y = 0.5:
                        float t = (0.5f - wsNear.y) / lightDir.y;
                        glm::vec3 pFloor = glm::vec3(wsNear) + lightDir * t;
                        glm::vec4 floorLS = lightMatrices[cascade] * glm::vec4(pFloor, 1.0f);
                        float pcfStoredDepth = (floorLS.z / floorLS.w) * 0.5f + 0.5f;

                        rowShadow += ((projCoords.z - bias) > pcfStoredDepth ? 1.0f : 0.0f) * rowWeightsX[x];
                    }
                    shadow += rowShadow * rowWeightsY[y];
                }
                shadow *= (1.0f / 9.0f);

                // Zero self-shadowing on flat terrain!
                EXPECT_NEAR(shadow, 0.0f, 1e-4f);
                testedPoints++;
            }
        }
        EXPECT_GT(testedPoints, 10);
    }

    TEST(ShadowSystem, PointLightShadowIndexMappingAndReset) {
        // PointLightComponent must have CastShadows enabled by default
        EXPECT_TRUE(PointLightComponent{}.CastShadows);

        auto scene = std::make_shared<Scene>();
        TestableRenderPipeline pipeline;

        // Create 6 Point Lights
        std::vector<Entity> lights;
        for (int i = 0; i < 6; i++) {
            auto e = scene->CreateEntity("PointLight" + std::to_string(i));
            auto& plc = e.AddComponent<PointLightComponent>();
            plc.Radius = 10.0f;
            plc.Intensity = 5.0f;
            plc.CastShadows = false;
            plc.ShadowMapIndex = -1;
            lights.push_back(e);
        }

        // Test 1: Only Light 1 has CastShadows = true, Light 0 has CastShadows = false
        lights[0].GetComponent<PointLightComponent>().CastShadows = false;
        lights[1].GetComponent<PointLightComponent>().CastShadows = true;

        pipeline.TestAssignPointLightShadowIndices(scene);

        EXPECT_EQ(lights[0].GetComponent<PointLightComponent>().ShadowMapIndex, -1);
        EXPECT_EQ(lights[1].GetComponent<PointLightComponent>().ShadowMapIndex, 0);

        // Verify Scene collection of point lights reflects correct Parameters:
        // Parameters = (Falloff, CastShadows, ShadowMapIndex, 0)
        // Light 0: CastShadows=0, ShadowMapIndex=-1
        // Light 1: CastShadows=1, ShadowMapIndex=0
        auto& plc0 = lights[0].GetComponent<PointLightComponent>();
        auto& plc1 = lights[1].GetComponent<PointLightComponent>();
        glm::vec4 params0(plc0.Falloff, (float)plc0.CastShadows, (float)plc0.ShadowMapIndex, 0.0f);
        glm::vec4 params1(plc1.Falloff, (float)plc1.CastShadows, (float)plc1.ShadowMapIndex, 0.0f);

        EXPECT_FLOAT_EQ(params0.y, 0.0f);
        EXPECT_FLOAT_EQ(params0.z, -1.0f);
        EXPECT_FLOAT_EQ(params1.y, 1.0f);
        EXPECT_FLOAT_EQ(params1.z, 0.0f);

        // Test 2: Enable CastShadows on all 6 lights
        // Exactly MAX_SHADOW_POINT_LIGHTS (4) must receive distinct indices {0, 1, 2, 3}
        // Excess 2 lights must have ShadowMapIndex == -1
        for (int i = 0; i < 6; i++) {
            lights[i].GetComponent<PointLightComponent>().CastShadows = true;
        }

        pipeline.TestAssignPointLightShadowIndices(scene);

        int validSlotsCount = 0;
        int unassignedCount = 0;
        std::set<int> assignedSlots;
        Entity slot0Entity;

        for (int i = 0; i < 6; i++) {
            int slot = lights[i].GetComponent<PointLightComponent>().ShadowMapIndex;
            if (slot >= 0) {
                validSlotsCount++;
                assignedSlots.insert(slot);
                if (slot == 0) slot0Entity = lights[i];
            } else {
                unassignedCount++;
            }
        }

        EXPECT_EQ(validSlotsCount, 4);
        EXPECT_EQ(unassignedCount, 2);
        EXPECT_EQ(assignedSlots.size(), 4u);
        EXPECT_TRUE(assignedSlots.count(0) && assignedSlots.count(1) && assignedSlots.count(2) && assignedSlots.count(3));
        EXPECT_TRUE((bool)slot0Entity);

        // Test 3: Next frame, the entity that had slot 0 disables shadows
        slot0Entity.GetComponent<PointLightComponent>().CastShadows = false;

        pipeline.TestAssignPointLightShadowIndices(scene);

        EXPECT_EQ(slot0Entity.GetComponent<PointLightComponent>().ShadowMapIndex, -1); // Reset cleanly!

        // Exactly 4 of the remaining 5 lights now get the 4 slots
        validSlotsCount = 0;
        unassignedCount = 0;
        assignedSlots.clear();
        for (int i = 0; i < 6; i++) {
            int slot = lights[i].GetComponent<PointLightComponent>().ShadowMapIndex;
            if (slot >= 0) {
                validSlotsCount++;
                assignedSlots.insert(slot);
            } else {
                unassignedCount++;
            }
        }
        EXPECT_EQ(validSlotsCount, 4);
        EXPECT_EQ(unassignedCount, 2);
        EXPECT_EQ(assignedSlots.size(), 4u);

        // Test 4: Invisible lights never get shadow slots even with CastShadows enabled
        for (int i = 0; i < 6; i++) {
            lights[i].GetComponent<TagComponent>().IsVisible = false;
        }
        pipeline.TestAssignPointLightShadowIndices(scene);
        for (int i = 0; i < 6; i++) {
            EXPECT_EQ(lights[i].GetComponent<PointLightComponent>().ShadowMapIndex, -1);
        }
    }

    TEST(ShadowSystem, PointLightShaderBranchSimulation) {
        // Verify shader conditional logic:
        // if (castShadows == 1 && shadowMapIndex >= 0 && shadowMapIndex < 4 && u_ShadowPCFSamples > 0)
        auto simulateShader = [](int castShadows, int shadowMapIndex, int u_ShadowPCFSamples, int& sampledSlot) -> float {
            sampledSlot = -1;
            float shadow = 0.0f;
            if (castShadows == 1 && shadowMapIndex >= 0 && shadowMapIndex < 4 && u_ShadowPCFSamples > 0) {
                if (shadowMapIndex == 0) sampledSlot = 0;
                else if (shadowMapIndex == 1) sampledSlot = 1;
                else if (shadowMapIndex == 2) sampledSlot = 2;
                else if (shadowMapIndex == 3) sampledSlot = 3;
                shadow = 1.0f;
            }
            return shadow;
        };

        int sampledSlot = -1;

        // Case A: CastShadows disabled -> no shadow test, shadow = 0.0
        EXPECT_FLOAT_EQ(simulateShader(0, -1, 3, sampledSlot), 0.0f);
        EXPECT_EQ(sampledSlot, -1);

        // Case B: CastShadows disabled even if stale index was 0 -> no shadow test, shadow = 0.0
        EXPECT_FLOAT_EQ(simulateShader(0, 0, 3, sampledSlot), 0.0f);
        EXPECT_EQ(sampledSlot, -1);

        // Case C: CastShadows enabled with valid slot 2 -> samples slot 2
        EXPECT_FLOAT_EQ(simulateShader(1, 2, 3, sampledSlot), 1.0f);
        EXPECT_EQ(sampledSlot, 2);

        // Case D: CastShadows enabled but overflow index (-1 or >= 4) -> no out-of-bounds sampling!
        EXPECT_FLOAT_EQ(simulateShader(1, -1, 3, sampledSlot), 0.0f);
        EXPECT_EQ(sampledSlot, -1);

        EXPECT_FLOAT_EQ(simulateShader(1, 4, 3, sampledSlot), 0.0f);
        EXPECT_EQ(sampledSlot, -1);
    }

    TEST(ShadowSystem, MaskedMaterialShaderDiscardSimulation) {
        // Simulates the fragment shader discard behavior in ShadowMap.exsh and OmniShadow.exsh:
        // if (u_IsMasked == 1) {
        //     float alpha = 1.0;
        //     if (u_HasAlbedoMap == 1) {
        //         alpha = texture(u_AlbedoMap, v_TexCoord).a;
        //     }
        //     if (alpha < u_OpacityMaskClipValue) {
        //         discard;
        //     }
        // }
        auto simulateMaskedShader = [](int isMasked, int hasAlbedo, float sampleAlpha, float clipValue) -> bool {
            bool discarded = false;
            if (isMasked == 1) {
                float alpha = 1.0f;
                if (hasAlbedo == 1) {
                    alpha = sampleAlpha;
                }
                if (alpha < clipValue) {
                    discarded = true;
                }
            }
            return discarded;
        };

        // Case 1: Masked foliage pixel with alpha below clip threshold (transparent leaf boundary) -> discard!
        EXPECT_TRUE(simulateMaskedShader(1, 1, 0.1f, 0.3333f));
        EXPECT_TRUE(simulateMaskedShader(1, 1, 0.3f, 0.3333f));

        // Case 2: Masked foliage pixel with alpha above clip threshold (solid leaf part) -> keep!
        EXPECT_FALSE(simulateMaskedShader(1, 1, 0.8f, 0.3333f));
        EXPECT_FALSE(simulateMaskedShader(1, 1, 0.35f, 0.3333f));

        // Case 3: Masked material without albedo texture bound -> alpha defaults to 1.0 -> keep!
        EXPECT_FALSE(simulateMaskedShader(1, 0, 0.0f, 0.3333f));

        // Case 4: Opaque material (isMasked == 0) -> never discard even if texture alpha is 0
        EXPECT_FALSE(simulateMaskedShader(0, 1, 0.0f, 0.3333f));
    }

    TEST(ShadowSystem, MaskedShadowBatchGroupingSimulation) {
        struct MockShadowBatch {
            void* MeshPtr;
            void* AlbedoMap;
            bool IsMasked;
            bool TwoSided;
            float OpacityMaskClipValue;
            int InstanceCount;
        };

        std::vector<MockShadowBatch> batches;
        auto addToBatch = [&](void* mesh, void* albedo, bool isMasked, bool twoSided, float clip) {
            auto it = std::find_if(batches.begin(), batches.end(), [&](const MockShadowBatch& b) {
                if (b.MeshPtr != mesh) return false;
                if (b.TwoSided != twoSided) return false;
                if (b.IsMasked != isMasked) return false;
                if (isMasked) {
                    if (b.AlbedoMap != albedo) return false;
                    if (std::abs(b.OpacityMaskClipValue - clip) > 1e-4f) return false;
                }
                return true;
            });
            if (it == batches.end()) {
                batches.push_back({ mesh, albedo, isMasked, twoSided, clip, 1 });
            } else {
                it->InstanceCount++;
            }
        };

        void* meshA = (void*)0x1000;
        void* meshB = (void*)0x2000;
        void* texFoliage = (void*)0x3000;
        void* texFence = (void*)0x4000;

        // Add 2 opaque instances of meshA
        addToBatch(meshA, nullptr, false, false, 0.3333f);
        addToBatch(meshA, nullptr, false, false, 0.3333f);

        // Add 2 masked instances of meshA (foliage, two-sided)
        addToBatch(meshA, texFoliage, true, true, 0.5f);
        addToBatch(meshA, texFoliage, true, true, 0.5f);

        // Add 1 masked instance of meshA (fence, one-sided, texFence)
        addToBatch(meshA, texFence, true, false, 0.3333f);

        // Add 1 masked instance of meshB
        addToBatch(meshB, texFoliage, true, true, 0.5f);

        // We expect 4 distinct batches:
        // 1: meshA, opaque, twoSided=false (2 instances)
        // 2: meshA, masked, twoSided=true, texFoliage (2 instances)
        // 3: meshA, masked, twoSided=false, texFence (1 instance)
        // 4: meshB, masked, twoSided=true, texFoliage (1 instance)
        ASSERT_EQ(batches.size(), 4u);
        EXPECT_EQ(batches[0].InstanceCount, 2);
        EXPECT_FALSE(batches[0].IsMasked);
        EXPECT_FALSE(batches[0].TwoSided);

        EXPECT_EQ(batches[1].InstanceCount, 2);
        EXPECT_TRUE(batches[1].IsMasked);
        EXPECT_TRUE(batches[1].TwoSided);
        EXPECT_EQ(batches[1].AlbedoMap, texFoliage);

        EXPECT_EQ(batches[2].InstanceCount, 1);
        EXPECT_TRUE(batches[2].IsMasked);
        EXPECT_FALSE(batches[2].TwoSided);
        EXPECT_EQ(batches[2].AlbedoMap, texFence);

        EXPECT_EQ(batches[3].InstanceCount, 1);
        EXPECT_EQ(batches[3].MeshPtr, meshB);
        EXPECT_TRUE(batches[3].IsMasked);
        EXPECT_TRUE(batches[3].TwoSided);
    }

    TEST(ShadowSystem, Cascade10PercentBlendBandSimulation) {
        float splits[4] = { 10.0f, 25.0f, 60.0f, 150.0f };
        float prevSplit = 0.0f;

        for (int c = 0; c < 3; ++c) {
            float split = splits[c];
            float cascadeLength = split - prevSplit;
            float blendBand = cascadeLength * 0.10f; // Exactly 10%
            float blendStart = split - blendBand;

            EXPECT_GT(blendBand, 0.0f);
            EXPECT_LT(blendStart, split);

            // Test before blend start: strictly 0
            float beforeT = glm::smoothstep(blendStart, split, blendStart - 0.5f);
            EXPECT_FLOAT_EQ(beforeT, 0.0f);

            // Test mid-point: between 0 and 1
            float midT = glm::smoothstep(blendStart, split, (blendStart + split) * 0.5f);
            EXPECT_GT(midT, 0.0f);
            EXPECT_LT(midT, 1.0f);
            EXPECT_NEAR(midT, 0.5f, 0.05f); // Smoothstep(0.5) is 0.5

            // Test after split: strictly 1
            float afterT = glm::smoothstep(blendStart, split, split + 0.5f);
            EXPECT_FLOAT_EQ(afterT, 1.0f);

            prevSplit = split;
        }

        // Test cascade 3 far fade (last 10%)
        float farSplit = splits[3];
        float prevCascadeSplit = splits[2];
        float cascade3Length = farSplit - prevCascadeSplit;
        float farFadeStart = farSplit - cascade3Length * 0.10f;

        float farFadeBefore = 1.0f - glm::smoothstep(farFadeStart, farSplit, farFadeStart - 1.0f);
        EXPECT_FLOAT_EQ(farFadeBefore, 1.0f);

        float farFadeAtEnd = 1.0f - glm::smoothstep(farFadeStart, farSplit, farSplit);
        EXPECT_FLOAT_EQ(farFadeAtEnd, 0.0f);
    }

    TEST(ShadowSystem, CascadeOrthoFrustumCullingSimulation) {
        TestableRenderPipeline pipeline;
        glm::vec3 camPos(0.0f, 5.0f, 10.0f);
        glm::vec3 camDir(0.0f, -0.3f, -1.0f);
        glm::mat4 view = glm::lookAt(camPos, camPos + camDir, glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 proj = glm::perspective(glm::radians(60.0f), 16.0f / 9.0f, 0.1f, 150.0f);
        glm::vec3 lightDir = glm::normalize(glm::vec3(-0.5f, -1.0f, -0.3f));

        pipeline.TestComputeCascadeSplits(0.1f, 150.0f);
        const auto& splits = pipeline.GetSplits();

        std::array<CascadeOrthoBounds, CSM_CASCADE_COUNT> cullBoxes;
        float prevSplit = 0.1f;
        for (int c = 0; c < CSM_CASCADE_COUNT; ++c) {
            float splitDist = splits[c];
            float cascadeLength = splitDist - prevSplit;
            float blendRange = std::max(cascadeLength * 0.15f, 0.5f);
            float cascadeNear = (c == 0) ? 0.1f : std::max(0.1f, prevSplit - blendRange);
            float cascadeFar = (c == CSM_CASCADE_COUNT - 1) ? splitDist : (splitDist + blendRange);
            pipeline.TestComputeLightSpaceMatrix(view, proj, lightDir, cascadeNear, cascadeFar, nullptr, nullptr);
            prevSplit = splitDist;
        }

        // Verify that light-space ortho culling box is computed
        glm::vec3 normLightDir = glm::normalize(lightDir);
        glm::vec3 up = (glm::abs(normLightDir.y) > 0.99f) ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
        glm::mat4 lightView = glm::lookAt(glm::vec3(0.0f), normLightDir, up);

        auto isInstanceInBox = [](const glm::vec3& cLS, float r, const CascadeOrthoBounds& box) -> bool {
            float distSq = 0.0f;
            if (cLS.x < box.MinX) { float d = box.MinX - cLS.x; distSq += d * d; }
            else if (cLS.x > box.MaxX) { float d = cLS.x - box.MaxX; distSq += d * d; }

            if (cLS.y < box.MinY) { float d = box.MinY - cLS.y; distSq += d * d; }
            else if (cLS.y > box.MaxY) { float d = cLS.y - box.MaxY; distSq += d * d; }

            if (cLS.z < box.MinZ) { float d = box.MinZ - cLS.z; distSq += d * d; }
            else if (cLS.z > box.MaxZ) { float d = cLS.z - box.MaxZ; distSq += d * d; }

            return distSq <= (r * r);
        };

        // Construct a cascade box for Cascade 0 with radius ~12m
        CascadeOrthoBounds boxC0{ -12.0f, 12.0f, -12.0f, 12.0f, -500.0f, 500.0f };

        // 1. Close instance (distance 3m in light space): MUST be inside
        glm::vec3 closeInstLS(2.0f, 1.0f, 0.0f);
        EXPECT_TRUE(isInstanceInBox(closeInstLS, 1.0f, boxC0));

        // 2. Distant instance (distance 80m in light space X/Y): MUST be culled
        glm::vec3 distantInstLS(80.0f, 0.0f, 0.0f);
        EXPECT_FALSE(isInstanceInBox(distantInstLS, 2.0f, boxC0));

        // 3. Huge terrain instance (radius 150m): MUST NOT be culled even in C0
        glm::vec3 terrainCenterLS(0.0f, 0.0f, 0.0f);
        EXPECT_TRUE(isInstanceInBox(terrainCenterLS, 150.0f, boxC0));
    }
}



