#include <gtest/gtest.h>
#include "Engivix/Core/UUID.h"
#include <unordered_set>
#include <thread>
#include <vector>

namespace Engivix {

    TEST(UUID, Generation) {
        UUID id1;
        UUID id2;
        EXPECT_NE((uint64_t)id1, (uint64_t)id2);
        EXPECT_NE((uint64_t)id1, 0);
    }

    TEST(UUID, CopyAndAssign) {
        UUID id1;
        UUID id2 = id1;
        EXPECT_EQ((uint64_t)id1, (uint64_t)id2);

        UUID id3;
        id3 = id1;
        EXPECT_EQ((uint64_t)id1, (uint64_t)id3);
    }

    TEST(UUID, Hashable) {
        std::unordered_set<UUID> uuidSet;
        UUID id1;
        UUID id2;
        uuidSet.insert(id1);
        
        EXPECT_TRUE(uuidSet.find(id1) != uuidSet.end());
        EXPECT_TRUE(uuidSet.find(id2) == uuidSet.end());
    }

    TEST(UUID, ThreadSafetyAndCollisions) {
        constexpr int numThreads = 8;
        constexpr int numPerThread = 20000;
        std::vector<std::thread> threads;
        std::vector<std::vector<uint64_t>> results(numThreads);

        for (int i = 0; i < numThreads; i++) {
            threads.push_back(std::thread([&results, i]() {
                results[i].reserve(numPerThread);
                for (int j = 0; j < numPerThread; j++) {
                    results[i].push_back((uint64_t)UUID());
                }
            }));
        }

        for (auto& t : threads) {
            t.join();
        }

        std::unordered_set<uint64_t> allUuids;
        allUuids.reserve(numThreads * numPerThread);
        for (const auto& res : results) {
            for (uint64_t val : res) {
                allUuids.insert(val);
            }
        }

        EXPECT_EQ(allUuids.size(), numThreads * numPerThread);
    }
}