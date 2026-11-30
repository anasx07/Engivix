#include <gtest/gtest.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include "Engivix/Renderer/Frustum.h"
#include "Engivix/Core/RenderPipeline.h"
#include <cmath>

namespace Engivix {

    TEST(MathUtilities, MatrixTranslation) {
        glm::mat4 identity = glm::mat4(1.0f);
        glm::vec3 translation(1.0f, 2.0f, 3.0f);
        glm::mat4 translated = glm::translate(identity, translation);
        
        glm::vec4 point(0.0f, 0.0f, 0.0f, 1.0f);
        glm::vec4 result = translated * point;
        
        EXPECT_FLOAT_EQ(result.x, 1.0f);
        EXPECT_FLOAT_EQ(result.y, 2.0f);
        EXPECT_FLOAT_EQ(result.z, 3.0f);
    }

    TEST(MathUtilities, VectorDotProduct) {
        glm::vec3 v1(1.0f, 0.0f, 0.0f);
        glm::vec3 v2(0.0f, 1.0f, 0.0f);
        glm::vec3 v3(1.0f, 0.0f, 0.0f);
        
        EXPECT_FLOAT_EQ(glm::dot(v1, v2), 0.0f); // Perpendicular
        EXPECT_FLOAT_EQ(glm::dot(v1, v3), 1.0f); // Parallel
    }

    TEST(MathUtilities, VectorCrossProduct) {
        glm::vec3 v1(1.0f, 0.0f, 0.0f);
        glm::vec3 v2(0.0f, 1.0f, 0.0f);
        
        glm::vec3 result = glm::cross(v1, v2);
        
        EXPECT_FLOAT_EQ(result.x, 0.0f);
        EXPECT_FLOAT_EQ(result.y, 0.0f);
        EXPECT_FLOAT_EQ(result.z, 1.0f);
    }

    TEST(FrustumTest, ExtractPlanesFromIdentity) {
        Frustum frustum;
        glm::mat4 vp = glm::mat4(1.0f);
        frustum.ExtractPlanes(vp);

        // Center sphere
        BoundingSphere sphere;
        sphere.Center = glm::vec3(0.0f);
        sphere.Radius = 0.5f;

        // Inside/intersecting
        EXPECT_TRUE(frustum.Intersects(sphere, glm::mat4(1.0f)));

        // Outside to the right
        BoundingSphere sphereRight;
        sphereRight.Center = glm::vec3(2.0f, 0.0f, 0.0f);
        sphereRight.Radius = 0.5f;
        EXPECT_FALSE(frustum.Intersects(sphereRight, glm::mat4(1.0f)));

        // Outside to the left
        BoundingSphere sphereLeft;
        sphereLeft.Center = glm::vec3(-2.0f, 0.0f, 0.0f);
        sphereLeft.Radius = 0.5f;
        EXPECT_FALSE(frustum.Intersects(sphereLeft, glm::mat4(1.0f)));
    }

    TEST(FrustumTest, ExtractPlanesFromZeroMatrix) {
        Frustum frustum;
        glm::mat4 zero = glm::mat4(0.0f);
        
        // This should not crash or create NaNs
        frustum.ExtractPlanes(zero);

        BoundingSphere sphere;
        sphere.Center = glm::vec3(0.0f);
        sphere.Radius = 1.0f;

        // Degenerate frustum should not cull
        EXPECT_TRUE(frustum.Intersects(sphere, glm::mat4(1.0f)));
        EXPECT_TRUE(frustum.Contains(glm::vec3(0.0f)));
    }

    TEST(FrustumTest, PerspectiveCulling) {
        Frustum frustum;
        glm::mat4 proj = glm::perspective(glm::radians(90.0f), 1.0f, 0.1f, 100.0f);
        glm::mat4 view = glm::lookAt(glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.0f, 1.0f, 0.0f));
        frustum.ExtractPlanes(proj * view);

        // Center sphere in view
        BoundingSphere sphereIn;
        sphereIn.Center = glm::vec3(0.0f, 0.0f, -5.0f);
        sphereIn.Radius = 1.0f;
        EXPECT_TRUE(frustum.Intersects(sphereIn, glm::mat4(1.0f)));

        // Sphere behind near plane
        BoundingSphere sphereBehind;
        sphereBehind.Center = glm::vec3(0.0f, 0.0f, 5.0f);
        sphereBehind.Radius = 1.0f;
        EXPECT_FALSE(frustum.Intersects(sphereBehind, glm::mat4(1.0f)));

        // Sphere past far plane
        BoundingSphere sphereFar;
        sphereFar.Center = glm::vec3(0.0f, 0.0f, -105.0f);
        sphereFar.Radius = 1.0f;
        EXPECT_FALSE(frustum.Intersects(sphereFar, glm::mat4(1.0f)));

        // Sphere far to the side (outside frustum)
        BoundingSphere sphereSide;
        sphereSide.Center = glm::vec3(10.0f, 0.0f, -5.0f);
        sphereSide.Radius = 1.0f;
        EXPECT_FALSE(frustum.Intersects(sphereSide, glm::mat4(1.0f)));
    }

    class TestRenderPipeline : public RenderPipeline {
    public:
        using RenderPipeline::ComputeLightSpaceMatrix;
    };

    TEST(RenderPipelineTest, UniqueCascadeMatrices) {
        TestRenderPipeline pipeline;
        glm::mat4 proj = glm::perspective(glm::radians(90.0f), 1.0f, 0.1f, 100.0f);
        glm::mat4 view = glm::lookAt(glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.0f, 1.0f, 0.0f));
        glm::vec3 lightDir = glm::normalize(glm::vec3(1.0f, -1.0f, -1.0f));

        // Compute matrices for different cascade depths
        glm::mat4 m1 = pipeline.ComputeLightSpaceMatrix(view, proj, lightDir, 0.1f, 10.0f);
        glm::mat4 m2 = pipeline.ComputeLightSpaceMatrix(view, proj, lightDir, 10.0f, 50.0f);

        // They must be different because they cover different sub-frustums
        for (int i = 0; i < 4; ++i) {
            for (int j = 0; j < 4; ++j) {
                if (glm::abs(m1[i][j] - m2[i][j]) > 1e-4f) {
                    SUCCEED();
                    return;
                }
            }
        }
        FAIL() << "Light space matrices for different cascades are identical!";
    }

    TEST(RenderPipelineTest, UpVectorDegeneracyFallback) {
        TestRenderPipeline pipeline;
        glm::mat4 proj = glm::perspective(glm::radians(90.0f), 1.0f, 0.1f, 100.0f);
        glm::mat4 view = glm::lookAt(glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.0f, 1.0f, 0.0f));

        // Light direction directly parallel to the Y axis (0, 1, 0)
        glm::vec3 lightDir1(0.0f, 1.0f, 0.0f);
        glm::mat4 m1 = pipeline.ComputeLightSpaceMatrix(view, proj, lightDir1, 0.1f, 10.0f);

        // Check for NaN elements in the resulting matrix
        for (int i = 0; i < 4; ++i) {
            for (int j = 0; j < 4; ++j) {
                EXPECT_FALSE(std::isnan(m1[i][j])) << "Matrix contains NaN at [" << i << "][" << j << "]";
            }
        }

        // Light direction directly parallel to the negative Y axis (0, -1, 0)
        glm::vec3 lightDir2(0.0f, -1.0f, 0.0f);
        glm::mat4 m2 = pipeline.ComputeLightSpaceMatrix(view, proj, lightDir2, 0.1f, 10.0f);

        // Check for NaN elements in the resulting matrix
        for (int i = 0; i < 4; ++i) {
            for (int j = 0; j < 4; ++j) {
                EXPECT_FALSE(std::isnan(m2[i][j])) << "Matrix contains NaN at [" << i << "][" << j << "]";
            }
        }
    }
}