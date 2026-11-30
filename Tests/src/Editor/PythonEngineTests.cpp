#include <gtest/gtest.h>
#include "Editor/Scripting/Python/PythonEngine.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"

using namespace Engivix;

TEST(PythonEngineTests, InitializationAndShutdown) {
    if (!PythonEngine::IsInitialized()) {
        PythonEngine::Init();
    }
    EXPECT_TRUE(PythonEngine::IsInitialized());

    // Execute basic arithmetic
    std::string result;
    bool success = PythonEngine::ExecuteString("2 + 2", &result);
    EXPECT_TRUE(success);
    EXPECT_EQ(result, "4");

    // Execute print and variable definition
    success = PythonEngine::ExecuteString("x = 42\nprint('x is', x)");
    EXPECT_TRUE(success);

    // Verify engivix module import and logging
    success = PythonEngine::ExecuteString("import engivix\nengivix.log_info('Hello from Google Test!')");
    EXPECT_TRUE(success);
}

TEST(PythonEngineTests, SceneAndEntityManipulation) {
    if (!PythonEngine::IsInitialized()) {
        PythonEngine::Init();
    }

    // Create scene via python
    std::string script = R"(
import engivix

scene = engivix.create_scene()
assert scene.is_valid

engivix.set_active_scene(scene)

# Create an entity
player = scene.create_entity("HeroPlayer")
assert player.is_valid
assert player.name == "HeroPlayer"

# Set transform
player.position = (10.0, 20.0, 30.0)
player.scale = (2.0, 2.0, 2.0)
pos = player.position
assert pos[0] == 10.0 and pos[1] == 20.0 and pos[2] == 30.0

# Add light
player.add_point_light(1.0, 0.5, 0.2, 5.0, 15.0)

# Find entity
found = scene.find_entity("HeroPlayer")
assert found.is_valid
assert found.name == "HeroPlayer"
)";

    bool success = PythonEngine::ExecuteString(script);
    EXPECT_TRUE(success);

    // Test error handling without crash
    EXPECT_FALSE(PythonEngine::ExecuteString("this_is_syntax_error_1234 %%%"));
}
