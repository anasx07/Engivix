#include <gtest/gtest.h>
#include "Engivix/Core/TaskScheduler.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Renderer/Material.h"
#include "Engivix/Renderer/GraphicsAPI.h"
#include <vector>
#include <mutex>
#include <chrono>
#include <thread>
#include <atomic>
#include <fstream>
#include <filesystem>

using namespace Engivix;

class TaskSchedulerTestsGraphicsAPI : public IGraphicsAPI {
public:
    uint32_t activeVAOs = 0;
    uint32_t activeVBOs = 0;
    uint32_t activeIBOs = 0;
    
    uint32_t deleteVAOCalls = 0;
    uint32_t deleteVBOBufferCalls = 0;
    uint32_t lastTextureInternalFormat = 0;

    void GenVertexArrays(int32_t n, uint32_t* arrays) override {
        for (int i = 0; i < n; ++i) {
            arrays[i] = ++activeVAOs;
        }
    }
    void GenBuffers(int32_t n, uint32_t* buffers) override {
        for (int i = 0; i < n; ++i) {
            buffers[i] = ++activeVBOs;
        }
    }
    void DeleteVertexArrays(int32_t n, const uint32_t* arrays) override {
        deleteVAOCalls += n;
    }
    void DeleteBuffers(int32_t n, const uint32_t* buffers) override {
        deleteVBOBufferCalls += n;
    }

    // All other virtual functions as no-ops
    void CreateTextures(uint32_t, int32_t, uint32_t*) override {}
    void CreateFramebuffers(int32_t, uint32_t*) override {}
    void DeleteTextures(int32_t, const uint32_t*) override {}
    void DeleteFramebuffers(int32_t, const uint32_t*) override {}
    void ActiveTexture(uint32_t) override {}
    void AttachShader(uint32_t, uint32_t) override {}
    void BindBuffer(uint32_t, uint32_t) override {}
    void BindFramebuffer(uint32_t, uint32_t) override {}
    void BindTexture(uint32_t, uint32_t) override {}
    void BindTextureUnit(uint32_t, uint32_t) override {}
    void BindVertexArray(uint32_t) override {}
    void BlendFunc(uint32_t, uint32_t) override {}
    void BufferData(uint32_t, intptr_t, const void*, uint32_t) override {}
    void BufferSubData(uint32_t, intptr_t, intptr_t, const void*) override {}
    uint32_t CheckFramebufferStatus(uint32_t) override { return 0x8CD5; } // GL_FRAMEBUFFER_COMPLETE
    void Clear(uint32_t) override {}
    void ClearColor(float, float, float, float) override {}
    void ClearBufferiv(uint32_t, int32_t, const int32_t*) override {}
    void PushDebugGroup(uint32_t, uint32_t, int32_t, const char*) override {}
    void PopDebugGroup() override {}
    void ColorMaski(uint32_t, uint8_t, uint8_t, uint8_t, uint8_t) override {}
    void CompileShader(uint32_t) override {}
    uint32_t CreateProgram() override { return 0; }
    uint32_t CreateShader(uint32_t) override { return 0; }
    void CullFace(uint32_t) override {}
    void PolygonMode(uint32_t, uint32_t) override {}
    void LineWidth(float) override {}
    void DeleteProgram(uint32_t) override {}
    void DeleteShader(uint32_t) override {}
    void DepthFunc(uint32_t) override {}
    void DepthMask(uint8_t) override {}
    void Disable(uint32_t) override {}
    void DrawBuffer(uint32_t) override {}
    void DrawBuffers(int32_t, const uint32_t*) override {}
    void DrawElements(uint32_t, int32_t, uint32_t, const void*) override {}
    void DrawElementsInstanced(uint32_t, int32_t, uint32_t, const void*, int32_t) override {}
    void Enable(uint32_t) override {}
    void EnableVertexAttribArray(uint32_t) override {}
    void FramebufferTexture2D(uint32_t, uint32_t, uint32_t, uint32_t, int32_t) override {}
    void GenTextures(int32_t, uint32_t*) override {}
    void GenFramebuffers(int32_t, uint32_t*) override {}
    void GenRenderbuffers(int32_t, uint32_t*) override {}
    void BindRenderbuffer(uint32_t, uint32_t) override {}
    void RenderbufferStorage(uint32_t, uint32_t, int32_t, int32_t) override {}
    void FramebufferRenderbuffer(uint32_t, uint32_t, uint32_t, uint32_t) override {}
    void DeleteRenderbuffers(int32_t, const uint32_t*) override {}
    void GenQueries(int32_t, uint32_t*) override {}
    void DeleteQueries(int32_t, const uint32_t*) override {}
    void BeginQuery(uint32_t, uint32_t) override {}
    void EndQuery(uint32_t) override {}
    void GetQueryObjectuiv(uint32_t, uint32_t, uint32_t*) override {}
    void GetProgramInfoLog(uint32_t, int32_t, int32_t*, char*) override {}
    void GetProgramiv(uint32_t, uint32_t, int32_t*) override {}
    void GetShaderInfoLog(uint32_t, int32_t, int32_t*, char*) override {}
    void GetShaderiv(uint32_t, uint32_t, int32_t*) override {}
    int32_t GetUniformLocation(uint32_t, const char*) override { return 0; }
    void LinkProgram(uint32_t) override {}
    void ProgramParameteri(uint32_t, uint32_t, int32_t) override {}
    void GetProgramBinary(uint32_t, int32_t, int32_t*, uint32_t*, void*) override {}
    void ProgramBinary(uint32_t, uint32_t, const void*, int32_t) override {}
    void ReadBuffer(uint32_t) override {}
    void ReadPixels(int32_t, int32_t, int32_t, int32_t, uint32_t, uint32_t, void*) override {}
    void ShaderSource(uint32_t, int32_t, const char* const*, const int32_t*) override {}
    void StencilFunc(uint32_t, int32_t, uint32_t) override {}
    void StencilMask(uint32_t) override {}
    void StencilOp(uint32_t, uint32_t, uint32_t) override {}
    void TexImage2D(uint32_t target, int32_t level, int32_t internalformat, int32_t width, int32_t height, int32_t border, uint32_t format, uint32_t type, const void* pixels) override {
        lastTextureInternalFormat = internalformat;
    }
    void TexImage2DMultisample(uint32_t, int32_t, uint32_t, int32_t, int32_t, uint8_t) override {}
    void TexImage3D(uint32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, uint32_t, uint32_t, const void*) override {}
    void TexParameteri(uint32_t, uint32_t, int32_t) override {}
    void TexStorage2D(uint32_t, int32_t, uint32_t, int32_t, int32_t) override {}
    void TextureParameteri(uint32_t, uint32_t, int32_t) override {}
    void TextureStorage2D(uint32_t texture, int32_t levels, uint32_t internalformat, int32_t width, int32_t height) override {
        lastTextureInternalFormat = internalformat;
    }
    void TextureSubImage2D(uint32_t, int32_t, int32_t, int32_t, int32_t, int32_t, uint32_t, uint32_t, const void*) override {}
    void Uniform1f(int32_t, float) override {}
    void Uniform1i(int32_t, int32_t) override {}
    void Uniform1iv(int32_t, int32_t, const int32_t*) override {}
    void Uniform2f(int32_t, float, float) override {}
    void Uniform3f(int32_t, float, float, float) override {}
    void Uniform4f(int32_t, float, float, float, float) override {}
    void UniformMatrix4fv(int32_t, int32_t, uint8_t, const float*) override {}
    void UseProgram(uint32_t) override {}
    void VertexAttribPointer(uint32_t, int32_t, uint32_t, uint8_t, int32_t, const void*) override {}
    void VertexAttribIPointer(uint32_t, int32_t, uint32_t, int32_t, const void*) override {}
    void VertexAttribDivisor(uint32_t, uint32_t) override {}
    void Viewport(int32_t, int32_t, int32_t, int32_t) override {}
    void Flush() override {}
    void BindBufferBase(uint32_t, uint32_t, uint32_t) override {}
    void GenerateMipmap(uint32_t) override {}
    void GetIntegerv(uint32_t, int32_t*) override {}
    void DrawArrays(uint32_t, int32_t, int32_t) override {}

    uint32_t GetUniformBlockIndex(uint32_t, const char*) override { return 0; }
    void UniformBlockBinding(uint32_t, uint32_t, uint32_t) override {}
    void DrawArraysInstanced(uint32_t, int32_t, int32_t, int32_t) override {}
    uint64_t GetTextureHandle(uint32_t) override { return 0; }
    void MakeTextureHandleResident(uint64_t) override {}
    void MakeTextureHandleNonResident(uint64_t) override {}
};

TEST(TaskSchedulerTests, PriorityOrdering) {
    // We will initialize a scheduler with 1 worker to ensure strict serialization and verify ordering
    TaskScheduler::Get().Initialize(1);

    std::vector<int> executedOrder;
    std::mutex vectorMutex;

    // Block the worker thread first so we can enqueue several tasks of different priorities
    std::mutex blockMutex;
    std::unique_lock<std::mutex> blockLock(blockMutex);
    
    TaskScheduler::Get().Enqueue([&blockMutex]() {
        // Wait until we unlock the blockMutex to let the other tasks enqueue
        std::unique_lock<std::mutex> lk(blockMutex);
    }, TaskPriority::Normal);

    // Enqueue tasks of different priorities:
    // T1: Low
    // T2: Normal
    // T3: High
    // T4: Low (FIFO check)
    // T5: High (FIFO check)
    TaskScheduler::Get().Enqueue([&executedOrder, &vectorMutex]() {
        std::lock_guard<std::mutex> lk(vectorMutex);
        executedOrder.push_back(1); // Low
    }, TaskPriority::Low);

    TaskScheduler::Get().Enqueue([&executedOrder, &vectorMutex]() {
        std::lock_guard<std::mutex> lk(vectorMutex);
        executedOrder.push_back(2); // Normal
    }, TaskPriority::Normal);

    TaskScheduler::Get().Enqueue([&executedOrder, &vectorMutex]() {
        std::lock_guard<std::mutex> lk(vectorMutex);
        executedOrder.push_back(3); // High
    }, TaskPriority::High);

    TaskScheduler::Get().Enqueue([&executedOrder, &vectorMutex]() {
        std::lock_guard<std::mutex> lk(vectorMutex);
        executedOrder.push_back(4); // Low (FIFO)
    }, TaskPriority::Low);

    TaskScheduler::Get().Enqueue([&executedOrder, &vectorMutex]() {
        std::lock_guard<std::mutex> lk(vectorMutex);
        executedOrder.push_back(5); // High (FIFO)
    }, TaskPriority::High);

    // Now unblock the worker thread
    blockLock.unlock();

    // Wait until all tasks execute
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    TaskScheduler::Get().Shutdown();

    // High priority tasks must execute first (3 and 5 in FIFO order: 3 then 5)
    // Then Normal priority task (2)
    // Then Low priority tasks (1 and 4 in FIFO order: 1 then 4)
    ASSERT_EQ(executedOrder.size(), 5);
    EXPECT_EQ(executedOrder[0], 3); // High
    EXPECT_EQ(executedOrder[1], 5); // High
    EXPECT_EQ(executedOrder[2], 2); // Normal
    EXPECT_EQ(executedOrder[3], 1); // Low
    EXPECT_EQ(executedOrder[4], 4); // Low
}

TEST(TaskSchedulerTests, Cancellation) {
    TaskScheduler::Get().Initialize(1);

    std::atomic<bool> taskRun{false};
    std::mutex blockMutex;
    std::unique_lock<std::mutex> blockLock(blockMutex);

    // Enqueue blocking task
    TaskScheduler::Get().Enqueue([&blockMutex]() {
        std::unique_lock<std::mutex> lk(blockMutex);
    });

    // Enqueue task to cancel
    TaskId cancelId = TaskScheduler::Get().Enqueue([&taskRun]() {
        taskRun = true;
    });

    // Enqueue task that shouldn't be cancelled (control)
    std::atomic<bool> controlRun{false};
    TaskId controlId = TaskScheduler::Get().Enqueue([&controlRun]() {
        controlRun = true;
    });

    EXPECT_NE(cancelId, 0u);
    EXPECT_NE(controlId, 0u);

    // Cancel task
    bool cancelRes = TaskScheduler::Get().Cancel(cancelId);
    EXPECT_TRUE(cancelRes);

    // Unblock worker
    blockLock.unlock();

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    TaskScheduler::Get().Shutdown();

    EXPECT_FALSE(taskRun.load());
    EXPECT_TRUE(controlRun.load());

    // Trying to cancel a completed task must return false
    bool cancelResCompleted = TaskScheduler::Get().Cancel(controlId);
    EXPECT_FALSE(cancelResCompleted);
}

TEST(TaskSchedulerTests, TaskDependencies) {
    TaskScheduler::Get().Initialize(1);

    std::atomic<int> step{0};

    // Enqueue task A (step 0 -> 1)
    TaskId idA = TaskScheduler::Get().Enqueue([&step]() {
        EXPECT_EQ(step.load(), 0);
        step = 1;
    });

    // Enqueue task B depending on A (must run after A sets step=1)
    TaskScheduler::Get().Enqueue([&step]() {
        EXPECT_EQ(step.load(), 1);
        step = 2;
    }, TaskPriority::Normal, nullptr, {idA});

    // Enqueue task C depending on nothing (runs freely)
    TaskId idC = TaskScheduler::Get().Enqueue([&step]() {
        step = 3;
    });

    // Enqueue task D depending on both A and C
    TaskScheduler::Get().Enqueue([&step]() {
        EXPECT_EQ(step.load(), 3);
        step = 4;
    }, TaskPriority::Normal, nullptr, {idA, idC});

    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    TaskScheduler::Get().Shutdown();
    EXPECT_EQ(step.load(), 4);
}

TEST(TaskSchedulerTests, FutureWithDependencies) {
    TaskScheduler::Get().Initialize(2);

    // Compute a value in task A, then consume it in task B via future
    auto futureA = TaskScheduler::Get().EnqueueWithResult<int>([]() {
        return 42;
    });

    auto futureB = TaskScheduler::Get().EnqueueWithResult<int>([&futureA]() {
        return futureA.get() * 2;
    }, TaskPriority::Normal, {});

    // Wait for both
    int result = futureB.get();
    EXPECT_EQ(result, 84);

    TaskScheduler::Get().Shutdown();
}

TEST(TaskSchedulerTests, DependencyChain) {
    TaskScheduler::Get().Initialize(1);

    std::vector<int> order;
    std::mutex mtx;

    auto record = [&](int v) {
        std::lock_guard<std::mutex> lk(mtx);
        order.push_back(v);
    };

    // Linear chain: T1 -> T2 -> T3 -> T4
    TaskId t1 = TaskScheduler::Get().Enqueue([&record]() { record(1); });
    TaskId t2 = TaskScheduler::Get().Enqueue([&record]() { record(2); }, TaskPriority::Normal, nullptr, {t1});
    TaskId t3 = TaskScheduler::Get().Enqueue([&record]() { record(3); }, TaskPriority::Normal, nullptr, {t2});
    TaskId t4 = TaskScheduler::Get().Enqueue([&record]() { record(4); }, TaskPriority::Normal, nullptr, {t3});

    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    TaskScheduler::Get().Shutdown();

    ASSERT_EQ(order.size(), 4);
    EXPECT_EQ(order[0], 1);
    EXPECT_EQ(order[1], 2);
    EXPECT_EQ(order[2], 3);
    EXPECT_EQ(order[3], 4);
}

TEST(TaskSchedulerTests, CancelReleasesDependents) {
    TaskScheduler::Get().Initialize(1);

    std::atomic<bool> depTaskRan{false};
    std::mutex blocker;
    std::unique_lock<std::mutex> blockLock(blocker);

    // Block the worker
    TaskScheduler::Get().Enqueue([&blocker]() {
        std::unique_lock<std::mutex> lk(blocker);
    });

    // Enqueue a task, then cancel it
    TaskId cancelledId = TaskScheduler::Get().Enqueue([]() {
        FAIL() << "Cancelled task should not run";
    });

    // Enqueue a dependent on the cancelled task — should still run (dep satisfied as "done")
    TaskScheduler::Get().Enqueue([&depTaskRan]() {
        depTaskRan = true;
    }, TaskPriority::Normal, nullptr, {cancelledId});

    EXPECT_TRUE(TaskScheduler::Get().Cancel(cancelledId));

    blockLock.unlock();
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    TaskScheduler::Get().Shutdown();
    EXPECT_TRUE(depTaskRan.load());
}

TEST(AssetStreamingTests, MeshStreamingProgressive) {
    TaskSchedulerTestsGraphicsAPI mockAPI;
    GraphicsAPI::SetImpl(&mockAPI);

    std::filesystem::path tempDir = "./test_mesh_streaming_temp";
    std::filesystem::create_directories(tempDir);

    struct RAII_Cleanup {
        std::filesystem::path path;
        ~RAII_Cleanup() {
            try { AssetManager::Clear(); std::filesystem::remove_all(path); } catch (...) {}
        }
    } cleanup{ tempDir };

    std::string meshPath = (tempDir / "tiny_mesh.obj").string();
    {
        std::ofstream out(meshPath);
        out << "v 0 0 0\n";
        out << "v 1 0 0\n";
        out << "v 0 1 0\n";
        out << "f 1 2 3\n";
    }

    TaskScheduler::Get().Initialize(1);
    AssetManager::Clear();

    AssetHandle handle = AssetManager::ImportAsset(meshPath);
    EXPECT_NE((uint64_t)handle, 0u);

    // 1st request: returns the placeholder mesh (cube mesh)
    auto placeholderMesh = AssetManager::GetMesh(handle);
    ASSERT_NE(placeholderMesh, nullptr);

    // Wait for background load to complete and swap in the real mesh
    auto start = std::chrono::steady_clock::now();
    bool loaded = false;
    while (std::chrono::steady_clock::now() - start < std::chrono::seconds(3)) {
        AssetManager::OnUpdate();
        auto mesh = AssetManager::GetMesh(handle);
        std::error_code ec;
        if (mesh && std::filesystem::equivalent(mesh->GetPath(), meshPath, ec)) { loaded = true; break; }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    EXPECT_TRUE(loaded);

    auto finalMesh = AssetManager::GetMesh(handle);
    ASSERT_NE(finalMesh, nullptr);
    std::error_code ec;
    EXPECT_TRUE(std::filesystem::equivalent(finalMesh->GetPath(), meshPath, ec));

    TaskScheduler::Get().Shutdown();
    GraphicsAPI::SetImpl(nullptr);
}

TEST(AssetStreamingTests, MaterialStreamingProgressive) {
    std::filesystem::path tempDir = "./test_material_streaming_temp";
    std::filesystem::create_directories(tempDir);

    struct RAII_Cleanup {
        std::filesystem::path path;
        ~RAII_Cleanup() {
            try { AssetManager::Clear(); std::filesystem::remove_all(path); } catch (...) {}
        }
    } cleanup{ tempDir };

    std::string matPath = (tempDir / "tiny_material.exmat").string();
    {
        std::ofstream out(matPath);
        out << "{\n";
        out << "  \"Version\": 1,\n";
        out << "  \"Properties\": {\n";
        out << "    \"Domain\": 0,\n";
        out << "    \"BlendMode\": 1,\n";
        out << "    \"ShadingModel\": 2\n";
        out << "  },\n";
        out << "  \"Parameters\": {}\n";
        out << "}\n";
    }

    TaskScheduler::Get().Initialize(1);
    AssetManager::Clear();

    AssetHandle handle = AssetManager::ImportAsset(matPath);
    EXPECT_NE((uint64_t)handle, 0u);

    // 1st request: returns the empty placeholder material
    auto placeholderMaterial = AssetManager::GetMaterial(handle);
    ASSERT_NE(placeholderMaterial, nullptr);
    EXPECT_EQ(placeholderMaterial->Properties.BlendMode, EBlendMode::Opaque); // default

    // Wait for background load to complete and swap in the real material
    auto start = std::chrono::steady_clock::now();
    bool loaded = false;
    while (std::chrono::steady_clock::now() - start < std::chrono::seconds(3)) {
        AssetManager::OnUpdate();
        auto mat = AssetManager::GetMaterial(handle);
        if (mat && mat->Properties.BlendMode == EBlendMode::Masked) { loaded = true; break; }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    EXPECT_TRUE(loaded);

    auto finalMaterial = AssetManager::GetMaterial(handle);
    ASSERT_NE(finalMaterial, nullptr);
    EXPECT_EQ(finalMaterial->Properties.BlendMode, EBlendMode::Masked);
    EXPECT_EQ(finalMaterial->Properties.ShadingModel, EShadingModel::Subsurface);

    TaskScheduler::Get().Shutdown();
}

TEST(TaskSchedulerTests, FutureWithException) {
    TaskScheduler::Get().Initialize(1);

    auto future = TaskScheduler::Get().EnqueueWithResult<int>([]() {
        throw std::runtime_error("Test exception");
        return 42;
    });

    EXPECT_THROW({
        try {
            future.get();
        } catch (const std::runtime_error& e) {
            EXPECT_STREQ(e.what(), "Test exception");
            throw;
        }
    }, std::runtime_error);

    TaskScheduler::Get().Shutdown();
}

TEST(TaskSchedulerTests, FutureWithCancellation) {
    TaskScheduler::Get().Initialize(1);

    std::mutex blockMutex;
    std::unique_lock<std::mutex> blockLock(blockMutex);

    // Block the worker thread first so we can cancel subsequent tasks
    TaskId blockId = TaskScheduler::Get().Enqueue([&blockMutex]() {
        std::unique_lock<std::mutex> lk(blockMutex);
    });

    auto future = TaskScheduler::Get().EnqueueWithResult<int>([]() {
        return 42;
    });

    TaskId cancelId = blockId + 1;

    bool cancelled = TaskScheduler::Get().Cancel(cancelId);
    EXPECT_TRUE(cancelled);

    blockLock.unlock();

    EXPECT_THROW({
        future.get();
    }, std::future_error);

    TaskScheduler::Get().Shutdown();
}

TEST(TaskSchedulerTests, PauseAndResumeWithIdleWorkers) {
    TaskScheduler::Get().Initialize(4);

    // Give workers time to settle into idle wait
    std::this_thread::sleep_for(std::chrono::milliseconds(20));

    // Pause while all workers are idle (previously deadlocked!)
    TaskScheduler::Get().Pause();
    EXPECT_TRUE(TaskScheduler::Get().IsPaused());

    // Resume workers
    TaskScheduler::Get().Resume();
    EXPECT_FALSE(TaskScheduler::Get().IsPaused());

    // Enqueue work to verify workers still function normally
    std::atomic<bool> workDone = false;
    TaskScheduler::Get().Enqueue([&workDone]() {
        workDone = true;
    });

    for (int i = 0; i < 100 && !workDone; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    EXPECT_TRUE(workDone);

    TaskScheduler::Get().Shutdown();
}

TEST(TaskSchedulerTests, PushRvalueReferencePreservation) {
    TaskScheduler::Get().Initialize(2);

    // Enqueue nested tasks from worker threads to exercise local queue pushing
    std::atomic<int> nestedExecuted = 0;
    constexpr int TotalTasks = 100;

    for (int i = 0; i < TotalTasks; ++i) {
        TaskScheduler::Get().Enqueue([&nestedExecuted]() {
            // This runs inside a worker thread, exercising local queue push
            TaskScheduler::Get().Enqueue([&nestedExecuted]() {
                nestedExecuted.fetch_add(1, std::memory_order_relaxed);
            });
        });
    }

    for (int i = 0; i < 200 && nestedExecuted.load() < TotalTasks; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    EXPECT_EQ(nestedExecuted.load(), TotalTasks);

    TaskScheduler::Get().Shutdown();
}

TEST(TaskSchedulerTests, DependentTaskAbortedOnFailure) {
    TaskScheduler::Get().Initialize(1);

    std::atomic<bool> depTaskRan{false};
    std::atomic<bool> transitiveDepRan{false};

    // Task that throws an exception
    TaskId failingTaskId = TaskScheduler::Get().Enqueue([]() {
        throw std::runtime_error("Simulated task failure");
    });

    // Dependent task on failingTaskId
    TaskId depTaskId = TaskScheduler::Get().Enqueue([&depTaskRan]() {
        depTaskRan = true;
    }, TaskPriority::Normal, nullptr, {failingTaskId});

    // Transitive dependent task on depTaskId
    TaskId transitiveId = TaskScheduler::Get().Enqueue([&transitiveDepRan]() {
        transitiveDepRan = true;
    }, TaskPriority::Normal, nullptr, {depTaskId});

    // Wait for the worker to process the failing task
    for (int i = 0; i < 50; ++i) {
        if (TaskScheduler::Get().GetTaskState(failingTaskId) == 3) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    // Give time to ensure dependents do NOT run
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    EXPECT_EQ(TaskScheduler::Get().GetTaskState(failingTaskId), 3); // Failed
    EXPECT_EQ(TaskScheduler::Get().GetTaskState(depTaskId), 3);     // Aborted
    EXPECT_EQ(TaskScheduler::Get().GetTaskState(transitiveId), 3);  // Aborted

    EXPECT_FALSE(depTaskRan.load());
    EXPECT_FALSE(transitiveDepRan.load());

    TaskScheduler::Get().Shutdown();
}

TEST(TaskSchedulerTests, WorkerQueuePopCASFailureRestoresBottom) {
    TaskScheduler::WorkerQueue queue;

    // Push 3 tasks
    int count = 0;
    queue.Push(Task{[&count]() { count += 1; }});
    queue.Push(Task{[&count]() { count += 2; }});
    queue.Push(Task{[&count]() { count += 3; }});

    EXPECT_EQ(queue.m_bottom.load(), 3);
    EXPECT_EQ(queue.m_top.load(), 0);

    // Simulate CAS failure on the slot for the last element (slot 2) by flipping m_hasTask to false
    int64_t targetSlot = 2 % TaskScheduler::WorkerQueue::Capacity;
    queue.m_hasTask[targetSlot].store(false, std::memory_order_seq_cst);

    Task poppedTask;
    bool popResult = queue.Pop(poppedTask);

    // Pop should fail because m_hasTask was false
    EXPECT_FALSE(popResult);
    // m_bottom must be restored to 3, NOT left decremented at 2!
    EXPECT_EQ(queue.m_bottom.load(), 3);

    // Now restore m_hasTask to true and pop again
    queue.m_hasTask[targetSlot].store(true, std::memory_order_seq_cst);
    EXPECT_TRUE(queue.Pop(poppedTask));
    EXPECT_EQ(queue.m_bottom.load(), 2);
    if (poppedTask.Work) poppedTask.Work();
    EXPECT_EQ(count, 3);
}

TEST(TaskSchedulerTests, WorkerQueueMemoryRetentionClearedImmediately) {
    TaskScheduler::WorkerQueue queue;

    std::weak_ptr<int> weakPop;
    {
        auto shared = std::make_shared<int>(42);
        weakPop = shared;
        queue.Push(Task{[shared]() {}});
    }
    // Before pop, shared_ptr is held in queue storage
    EXPECT_EQ(weakPop.use_count(), 1);

    // Pop the task into a local variable and then destroy the local Task
    {
        Task popped;
        EXPECT_TRUE(queue.Pop(popped));
        EXPECT_EQ(weakPop.use_count(), 1); // held only by `popped`
    }
    // After `popped` is destroyed, the queue slot must have been cleared with Task{}, so use_count is 0!
    EXPECT_EQ(weakPop.use_count(), 0);
    EXPECT_TRUE(weakPop.expired());

    // Test the same for Steal
    std::weak_ptr<int> weakSteal;
    {
        auto shared = std::make_shared<int>(99);
        weakSteal = shared;
        queue.Push(Task{[shared]() {}});
    }
    EXPECT_EQ(weakSteal.use_count(), 1);

    {
        Task stolen;
        EXPECT_TRUE(queue.Steal(stolen));
        EXPECT_EQ(weakSteal.use_count(), 1); // held only by `stolen`
    }
    // After `stolen` is destroyed, the queue slot must have been cleared with Task{}!
    EXPECT_EQ(weakSteal.use_count(), 0);
    EXPECT_TRUE(weakSteal.expired());
}

TEST(TaskSchedulerTests, FlushWorkerQueuesDrainsAllTasks) {
    TaskScheduler::Get().Initialize(4);

    std::atomic<int> counter{0};
    constexpr int TotalTasks = 150;

    for (int i = 0; i < TotalTasks; ++i) {
        TaskScheduler::Get().Enqueue([&counter]() {
            std::this_thread::sleep_for(std::chrono::microseconds(100));
            counter.fetch_add(1, std::memory_order_relaxed);
        });
    }

    // Flush all worker queues and wait for completion
    TaskScheduler::Get().FlushWorkerQueues();

    EXPECT_EQ(counter.load(), TotalTasks);
    EXPECT_EQ(TaskScheduler::Get().GetInFlightTaskCount(), 0);

    TaskScheduler::Get().Shutdown();
}

TEST(TaskSchedulerTests, FrameTaskTrackingAndSync) {
    TaskScheduler::Get().Initialize(2);

    std::atomic<bool> taskStarted{false};
    std::atomic<bool> taskCanFinish{false};
    std::atomic<bool> taskCompleted{false};

    TaskId id = TaskScheduler::Get().EnqueueFrameTask([&]() {
        taskStarted.store(true, std::memory_order_release);
        while (!taskCanFinish.load(std::memory_order_acquire)) {
            std::this_thread::yield();
        }
        taskCompleted.store(true, std::memory_order_release);
    });

    EXPECT_NE(id, 0);

    // Wait until task starts
    while (!taskStarted.load(std::memory_order_acquire)) {
        std::this_thread::yield();
    }

    EXPECT_GE(TaskScheduler::Get().GetActiveFrameTaskCount(), 1);
    EXPECT_GE(FrameAlloc::GetActiveFrameTaskCount(), 1);

    taskCanFinish.store(true, std::memory_order_release);

    TaskScheduler::Get().WaitForFrameTasks();

    EXPECT_TRUE(taskCompleted.load());
    EXPECT_EQ(TaskScheduler::Get().GetActiveFrameTaskCount(), 0);
    EXPECT_EQ(FrameAlloc::GetActiveFrameTaskCount(), 0);

    TaskScheduler::Get().Shutdown();
}

TEST(TaskSchedulerTests, FrameAllocSynchronizationPreventsCorruptionAcrossFrames) {
    TaskScheduler::Get().Initialize(2);
    FrameAlloc::Init(1024 * 1024);

    FrameAlloc::SetPreNewFrameCallback([]() {
        TaskScheduler::Get().FlushWorkerQueues();
    });

    std::atomic<bool> memoryValid{true};
    std::atomic<bool> taskFinished{false};

    // Launch async worker task that allocates temporary frame memory and holds it
    TaskScheduler::Get().EnqueueFrameTask([&memoryValid, &taskFinished]() {
        constexpr size_t Count = 50;
        uint32_t* data = static_cast<uint32_t*>(FrameAlloc::Alloc(Count * sizeof(uint32_t)));
        if (!data) {
            memoryValid.store(false);
            taskFinished.store(true);
            return;
        }

        for (size_t i = 0; i < Count; ++i) {
            data[i] = static_cast<uint32_t>(0xDEAD0000 + i);
        }

        // Simulate async reading over time
        std::this_thread::sleep_for(std::chrono::milliseconds(30));

        // Verify pattern is intact
        for (size_t i = 0; i < Count; ++i) {
            if (data[i] != static_cast<uint32_t>(0xDEAD0000 + i)) {
                memoryValid.store(false);
            }
        }
        taskFinished.store(true);
    });

    // Main thread calls NewFrame immediately
    // Because FrameAlloc::NewFrame() flushes worker queues and waits for frame tasks,
    // it will wait for the task above to finish before resetting the arena!
    FrameAlloc::NewFrame();

    EXPECT_TRUE(taskFinished.load());
    EXPECT_TRUE(memoryValid.load());

    FrameAlloc::Shutdown();
    TaskScheduler::Get().Shutdown();
}

TEST(TaskSchedulerTests, DispatchAndWaitForCounter) {
    auto& ts = TaskScheduler::Get();
    ts.Initialize(4);

    std::atomic<int> counterWork{0};
    TaskCounter counter{0};

    ts.Dispatch([&counterWork]() {
        counterWork.fetch_add(42, std::memory_order_relaxed);
    }, &counter);

    ts.WaitForCounter(counter, 0);

    EXPECT_EQ(counterWork.load(), 42);
    EXPECT_EQ(counter.load(), 0);
    EXPECT_EQ(ts.GetInFlightTaskCount(), 0);

    ts.Shutdown();
}

TEST(TaskSchedulerTests, NestedWaitForCounterWorkStealing) {
    auto& ts = TaskScheduler::Get();
    ts.Initialize(1); // Single worker proves WaitForCounter inline work-stealing never deadlocks

    TaskCounter parentCounter{0};
    std::atomic<int> childResultsSum{0};
    std::atomic<bool> parentCompleted{false};

    ts.Dispatch([&]() {
        TaskCounter childCounter{0};
        constexpr int kNumChildren = 16;

        for (int i = 0; i < kNumChildren; ++i) {
            ts.Dispatch([&childResultsSum, i]() {
                childResultsSum.fetch_add(i + 1, std::memory_order_relaxed);
            }, &childCounter);
        }

        ts.WaitForCounter(childCounter, 0);

        EXPECT_EQ(childCounter.load(), 0);
        parentCompleted.store(true, std::memory_order_release);
    }, &parentCounter);

    ts.WaitForCounter(parentCounter, 0);

    EXPECT_TRUE(parentCompleted.load());
    EXPECT_EQ(childResultsSum.load(), 136);
    EXPECT_EQ(ts.GetInFlightTaskCount(), 0);

    ts.Shutdown();
}

TEST(TaskSchedulerTests, ParallelForAndDispatchParallelFor) {
    auto& ts = TaskScheduler::Get();
    ts.Initialize(4);

    constexpr uint32_t kTotalElements = 10000;
    constexpr uint32_t kBatchSize = 250;
    std::vector<int> data(kTotalElements, 0);

    ts.ParallelFor(
        kTotalElements,
        kBatchSize,
        [&data](uint32_t start, uint32_t count) {
            for (uint32_t i = start; i < start + count; ++i) {
                data[i] = static_cast<int>(i * 3 + 1);
            }
        }
    );

    for (uint32_t i = 0; i < kTotalElements; ++i) {
        ASSERT_EQ(data[i], static_cast<int>(i * 3 + 1));
    }

    std::vector<int> asyncData(kTotalElements, 0);
    TaskCounter asyncCounter{0};
    ts.DispatchParallelFor(
        kTotalElements,
        kBatchSize,
        [&asyncData](uint32_t start, uint32_t count) {
            for (uint32_t i = start; i < start + count; ++i) {
                asyncData[i] = static_cast<int>(i * 5 + 2);
            }
        },
        asyncCounter
    );
    ts.WaitForCounter(asyncCounter, 0);

    for (uint32_t i = 0; i < kTotalElements; ++i) {
        ASSERT_EQ(asyncData[i], static_cast<int>(i * 5 + 2));
    }
    EXPECT_EQ(ts.GetInFlightTaskCount(), 0);

    ts.Shutdown();
}

TEST(TaskSchedulerTests, WorkStealingHighContentionCounter) {
    auto& ts = TaskScheduler::Get();
    ts.Initialize(4);

    constexpr int kJobCount = 1000;
    std::atomic<int> accumulated{0};
    TaskCounter counter{0};

    for (int i = 0; i < kJobCount; ++i) {
        ts.Dispatch([&accumulated]() {
            accumulated.fetch_add(1, std::memory_order_relaxed);
        }, &counter);
    }

    ts.WaitForCounter(counter, 0);

    EXPECT_EQ(accumulated.load(), kJobCount);
    EXPECT_EQ(counter.load(), 0);
    EXPECT_EQ(ts.GetInFlightTaskCount(), 0);

    ts.Shutdown();
}

TEST(TaskSchedulerTests, DependentBarrierConcurrentSubmitStress) {
    auto& ts = TaskScheduler::Get();
    ts.Initialize(4);

    // Tightly reproduces Scene::UpdateRuntime DAG barrier submission where workers pop leaf
    // tasks concurrently with EnqueueWithResult setting the 0x80 dependent bit.
    constexpr int kIterations = 5000;
    std::atomic<int> leafExecuted{0};
    for (int iter = 0; iter < kIterations; ++iter) {
        std::vector<TaskId> leaves;
        leaves.reserve(4);
        for (int t = 0; t < 4; ++t) {
            leaves.push_back(ts.Enqueue([&leafExecuted]() {
                leafExecuted.fetch_add(1, std::memory_order_relaxed);
            }));
        }
        auto barrier = ts.EnqueueWithResult<bool>([]() { return true; }, TaskPriority::Normal, leaves);
        EXPECT_TRUE(barrier.get());
    }

    ts.FlushWorkerQueues();
    EXPECT_EQ(leafExecuted.load(), kIterations * 4);
    EXPECT_EQ(ts.GetInFlightTaskCount(), 0);

    ts.Shutdown();
}
