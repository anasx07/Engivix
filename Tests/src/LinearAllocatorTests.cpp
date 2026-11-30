#include <gtest/gtest.h>
#include "Engivix/Core/Memory.h"

namespace Engivix {

    TEST(LinearAllocator, BasicAllocation) {
        LinearAllocator allocator(1024);
        
        void* p1 = allocator.Allocate(100);
        EXPECT_NE(p1, nullptr);
        
        void* p2 = allocator.Allocate(200);
        EXPECT_NE(p2, nullptr);
        EXPECT_GT((char*)p2, (char*)p1);
    }

    TEST(LinearAllocator, Reset) {
        LinearAllocator allocator(1024);
        
        void* p1 = allocator.Allocate(100);
        allocator.Reset();
        void* p3 = allocator.Allocate(50);
        EXPECT_EQ(p3, p1); // After reset, should reuse start of buffer
    }

    TEST(LinearAllocator, OutOfMemory) {
        LinearAllocator allocator(100);
        
        void* p1 = allocator.Allocate(60);
        EXPECT_NE(p1, nullptr);
        
        void* p2 = allocator.Allocate(50);
        EXPECT_EQ(p2, nullptr); // Should fail
    }

    TEST(LinearAllocator, FrameAllocFallback) {
        // Test our safety fallback fix
        LinearAllocator& arena = FrameAlloc::GetArena();
        // Since we haven't called Init(), it should return the fallback (size 0)
        void* p = arena.Allocate(10);
        EXPECT_EQ(p, nullptr);
    }

    TEST(LinearAllocator, SimdAlignment) {
        LinearAllocator allocator(4096);

        void* p32 = allocator.Allocate(64, kSimdAlign32);
        EXPECT_NE(p32, nullptr);
        EXPECT_EQ(reinterpret_cast<uintptr_t>(p32) % kSimdAlign32, 0);

        void* p64 = allocator.Allocate(64, kSimdAlign64);
        EXPECT_NE(p64, nullptr);
        EXPECT_EQ(reinterpret_cast<uintptr_t>(p64) % kSimdAlign64, 0);
    }

    TEST(LinearAllocator, SimdFrameVectorAlignment) {
        // Ensure SimdFrameVector guarantees 64-byte alignment for float data
        FrameAlloc::Init(4096);

        SimdFrameVector<float> vec;
        vec.assign({ 1.0f, 2.0f, 3.0f, 4.0f });
        ASSERT_GE(vec.size(), 4);
        EXPECT_EQ(reinterpret_cast<uintptr_t>(vec.data()) % kSimdAlign64, 0);

        FrameAlloc::Shutdown();
    }

}