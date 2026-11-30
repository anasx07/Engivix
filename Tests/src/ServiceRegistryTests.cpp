#include <gtest/gtest.h>
#include "Engivix/Core/Service.h"

namespace Engivix {

    struct DummyService {};

    TEST(ServiceRegistryTests, InstanceResetOnShutdown) {
        ServiceRegistry registry;
        DummyService service;

        // Ensure it starts clean
        registry.ResetInstance<DummyService>();
        EXPECT_FALSE(Service<DummyService>::IsRegistered());

        // Register
        registry.SetInstance(service);
        EXPECT_TRUE(Service<DummyService>::IsRegistered());
        EXPECT_EQ(&Service<DummyService>::Get(), &service);

        // Shutdown should clear it
        registry.ShutdownAll();
        EXPECT_FALSE(Service<DummyService>::IsRegistered());
    }

    TEST(ServiceRegistryTests, ManualResetInstance) {
        ServiceRegistry registry;
        DummyService service;

        // Ensure it starts clean
        registry.ResetInstance<DummyService>();
        EXPECT_FALSE(Service<DummyService>::IsRegistered());

        // Register
        registry.SetInstance(service);
        EXPECT_TRUE(Service<DummyService>::IsRegistered());

        // Manual reset should clear it
        registry.ResetInstance<DummyService>();
        EXPECT_FALSE(Service<DummyService>::IsRegistered());
    }
}
