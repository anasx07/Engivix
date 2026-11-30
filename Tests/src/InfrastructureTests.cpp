#include <gtest/gtest.h>
#include <Engivix/Core/Profiler.h>
#include <Engivix/Core/Variant.h>
#include <Engivix/Core/BlueprintRuntime.h>
#include <Engivix/Core/BlueprintCallStack.h>
#include <Engivix/Core/Ref.h>
#include <Engivix/Core/RefCounted.h>
#include <Engivix/Core/Memory.h>
#include <Engivix/Core/EventBus.h>
#include <Engivix/Events.h>
#include <Engivix/Core/VFS.h>
#include <Engivix/Core/CommandHistory.h>
#include <Engivix/Core/SystemGraph.h>
#include <Engivix/Core/MessageQueue.h>
#include <Engivix/Core/RIDOwner.h>
#include <Engivix/Core/AssetManager.h>
#include <Engivix/Renderer/Material.h>
#include <Engivix/Renderer/MaterialSerializer.h>
#include <Engivix/Renderer/DrawCommand.h>
#include <Engivix/Scene/Scene.h>
#include <Engivix/Scene/SceneSerializer.h>
#include <Engivix/Scene/Components.h>
#include <Engivix/Core/Archive.h>
#include <Engivix/Core/UUID.h>
#include <Engivix/Core/DynamicLibrary.h>
#include <Engivix/Core/Plugin.h>
#include <Engivix/Physics/PhysicsWorld.h>
#include <Engivix/Physics/PhysicsWorld3D.h>
#include <Engivix/Scripting/ScriptEngine.h>
#include <Engivix/Scripting/LuaScriptBackend.h>
#include <Engivix/Scripting/Cpp/CppScriptBackend.h>
#include <Engivix/UI/IGUI.h>
#include <Engivix/UI/IGUISerializer.h>
#include <Engivix/UI/UIEngine.h>
#include <EngivixUI/Runtime/Managers/LayoutManager.h>
#include <EngivixUI/Runtime/Input/InputRouter.h>
#include <EngivixUI/Runtime/Core/Base/SWidget.h>
#include <fstream>
#include <filesystem>
#include <thread>
#include <atomic>
#include <vector>
#include <Engivix/Core/Service.h>
#include <Engivix/Core/InputManager.h>
#include <Engivix/Window.h>
#include <unordered_set>

// ═══════════════════════════════════════════════════════════════
//  1. Profiler Tests
// ═══════════════════════════════════════════════════════════════

TEST(ProfilerTests, SessionLifecycleAndTraceGeneration) {
    std::string testTraceFile = "profiler_test_trace.json";
    if (std::filesystem::exists(testTraceFile)) {
        std::filesystem::remove(testTraceFile);
    }

    ENG_PROFILE_BEGIN_SESSION("TestSession", testTraceFile);
    {
        ENG_PROFILE_SCOPE("ScopeA");
        for (volatile int i = 0; i < 1000; ++i) {}
    }
    {
        ENG_PROFILE_SCOPE("ScopeB");
        for (volatile int i = 0; i < 500; ++i) {}
    }
    ENG_PROFILE_END_SESSION();

    // Verify trace file exists and contains valid JSON markers
    ASSERT_TRUE(std::filesystem::exists(testTraceFile));

    std::ifstream file(testTraceFile);
    ASSERT_TRUE(file.is_open());

    std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    file.close();

    EXPECT_NE(content.find("\"traceEvents\":["), std::string::npos);
    EXPECT_NE(content.find("\"name\":\"ScopeA\""), std::string::npos);
    EXPECT_NE(content.find("\"name\":\"ScopeB\""), std::string::npos);
    EXPECT_NE(content.find("]}"), std::string::npos);

    // Clean up
    std::filesystem::remove(testTraceFile);
}

TEST(ProfilerTests, FrameProfileMacro) {
    std::string testTraceFile = "profiler_frame_trace.json";
    if (std::filesystem::exists(testTraceFile)) {
        std::filesystem::remove(testTraceFile);
    }

    ENG_PROFILE_BEGIN_SESSION("FrameSession", testTraceFile);
    {
        ENG_PROFILE_FRAME("RenderFrame");
        for (volatile int i = 0; i < 200; ++i) {}
    }
    ENG_PROFILE_END_SESSION();

    ASSERT_TRUE(std::filesystem::exists(testTraceFile));
    std::ifstream file(testTraceFile);
    std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    file.close();

    EXPECT_NE(content.find("\"name\":\"RenderFrame\""), std::string::npos);
    std::filesystem::remove(testTraceFile);
}

// ═══════════════════════════════════════════════════════════════
//  2. Variant Tests
// ═══════════════════════════════════════════════════════════════

TEST(VariantTests, FundamentalTypesAndSSO) {
    using namespace Engivix;

    // Nil
    Variant vNil;
    EXPECT_TRUE(vNil.IsNil());
    EXPECT_FALSE(vNil.IsValid());

    // Bool
    Variant vBool(true);
    EXPECT_EQ(vBool.GetType(), Variant::Type::Bool);
    EXPECT_TRUE(ConvertVariant<bool>(vBool));

    // Int & Float conversion
    Variant vInt(42);
    EXPECT_EQ(vInt.GetType(), Variant::Type::Int);
    EXPECT_EQ(ConvertVariant<int>(vInt), 42);
    EXPECT_FLOAT_EQ(ConvertVariant<float>(vInt), 42.0f);

    // Double
    Variant vDouble(3.14159);
    EXPECT_EQ(vDouble.GetType(), Variant::Type::Double);
    EXPECT_NEAR(ConvertVariant<double>(vDouble), 3.14159, 1e-4);

    // String SSO
    std::string sampleStr = "EngivixEngine_FastSSO";
    Variant vStr(sampleStr);
    EXPECT_EQ(vStr.GetType(), Variant::Type::String);
    EXPECT_EQ(ConvertVariant<std::string>(vStr), sampleStr);

    // Vectors
    glm::vec2 v2(1.0f, 2.0f);
    Variant varV2(v2);
    EXPECT_EQ(varV2.GetType(), Variant::Type::Vec2);
    EXPECT_EQ(ConvertVariant<glm::vec2>(varV2), v2);

    glm::vec3 v3(10.0f, 20.0f, 30.0f);
    Variant varV3(v3);
    EXPECT_EQ(varV3.GetType(), Variant::Type::Vec3);
    EXPECT_EQ(ConvertVariant<glm::vec3>(varV3), v3);

    glm::vec4 v4(0.1f, 0.2f, 0.3f, 1.0f);
    Variant varV4(v4);
    EXPECT_EQ(varV4.GetType(), Variant::Type::Vec4);
    EXPECT_EQ(ConvertVariant<glm::vec4>(varV4), v4);

    // Equality
    Variant vIntCopy(42);
    EXPECT_EQ(vInt, vIntCopy);
    EXPECT_NE(vInt, vBool);
}

TEST(VariantTests, BPVariantInterop) {
    using namespace Engivix;

    // Convert BPVariant to Variant and back
    BPVariant bpFloat = 123.45f;
    Variant vFloat = ToVariant(bpFloat);
    EXPECT_EQ(vFloat.GetType(), Variant::Type::Float);
    EXPECT_FLOAT_EQ(ConvertVariant<float>(vFloat), 123.45f);

    BPVariant backBpFloat = ToBPVariant(vFloat);
    EXPECT_TRUE(std::holds_alternative<float>(backBpFloat));
    EXPECT_FLOAT_EQ(std::get<float>(backBpFloat), 123.45f);

    // String interop
    BPVariant bpStr = std::string("Hello Blueprint");
    Variant vStr = ToVariant(bpStr);
    EXPECT_EQ(vStr.GetType(), Variant::Type::String);
    EXPECT_EQ(ConvertVariant<std::string>(vStr), "Hello Blueprint");

    BPVariant backBpStr = ToBPVariant(vStr);
    EXPECT_TRUE(std::holds_alternative<std::string>(backBpStr));
    EXPECT_EQ(std::get<std::string>(backBpStr), "Hello Blueprint");

    // Vec3 interop
    glm::vec3 testVec(1.0f, 2.0f, 3.0f);
    BPVariant bpVec = testVec;
    Variant vVec = ToVariant(bpVec);
    EXPECT_EQ(vVec.GetType(), Variant::Type::Vec3);
    EXPECT_EQ(ConvertVariant<glm::vec3>(vVec), testVec);

    BPVariant backBpVec = ToBPVariant(vVec);
    EXPECT_TRUE(std::holds_alternative<glm::vec3>(backBpVec));
    EXPECT_EQ(std::get<glm::vec3>(backBpVec), testVec);
}

// ═══════════════════════════════════════════════════════════════
//  3. RuntimeGraph Decoupled Traversal Tests
// ═══════════════════════════════════════════════════════════════

TEST(RuntimeGraphTests, TraversalAndNextExecNode) {
    using namespace Engivix;

    RuntimeGraph graph;

    RuntimeNode node1;
    node1.Id = "node_1";
    node1.NodeType = "event_begin_play";
    RuntimePin node1Out;
    node1Out.Id = "pin_1_out";
    node1Out.Name = Pins::Exec;
    node1Out.Type = Pins::Exec;
    node1Out.Direction = RuntimePinDirection::Output;
    node1Out.Links.push_back({ "node_2", Pins::Exec });
    node1.OutputPins.push_back(node1Out);

    RuntimeNode node2;
    node2.Id = "node_2";
    node2.NodeType = "print_string";
    RuntimePin node2In;
    node2In.Id = "pin_2_in";
    node2In.Name = Pins::Exec;
    node2In.Type = Pins::Exec;
    node2In.Direction = RuntimePinDirection::Input;
    node2.InputPins.push_back(node2In);

    RuntimePin node2Out;
    node2Out.Id = "pin_2_out";
    node2Out.Name = Pins::Exec;
    node2Out.Type = Pins::Exec;
    node2Out.Direction = RuntimePinDirection::Output;
    node2Out.Links.push_back({ "node_3", Pins::Exec });
    node2.OutputPins.push_back(node2Out);

    RuntimeNode node3;
    node3.Id = "node_3";
    node3.NodeType = "print_string";
    RuntimePin node3In;
    node3In.Id = "pin_3_in";
    node3In.Name = Pins::Exec;
    node3In.Type = Pins::Exec;
    node3In.Direction = RuntimePinDirection::Input;
    node3.InputPins.push_back(node3In);

    graph.Nodes[node1.Id] = node1;
    graph.Nodes[node2.Id] = node2;
    graph.Nodes[node3.Id] = node3;

    // Find next exec node
    const RuntimeNode* next = graph.FindNextExecNode(&graph.Nodes["node_1"]);
    ASSERT_NE(next, nullptr);
    EXPECT_EQ(next->Id, "node_2");

    const RuntimeNode* afterNext = graph.FindNextExecNode(next);
    ASSERT_NE(afterNext, nullptr);
    EXPECT_EQ(afterNext->Id, "node_3");

    EXPECT_EQ(graph.FindNextExecNode(afterNext), nullptr);

    // Collect reachable nodes
    auto reachable = graph.CollectReachableNodes(&graph.Nodes["node_1"]);
    ASSERT_EQ(reachable.size(), 3);
    EXPECT_EQ(reachable[0]->Id, "node_1");
    EXPECT_EQ(reachable[1]->Id, "node_2");
    EXPECT_EQ(reachable[2]->Id, "node_3");

    // Acyclic check
    EXPECT_FALSE(graph.HasCycle(&graph.Nodes["node_1"]));
}

TEST(RuntimeGraphTests, CycleDetection) {
    using namespace Engivix;

    RuntimeGraph graph;

    // Create a 2-node cycle: nodeA -> nodeB -> nodeA
    RuntimeNode nodeA;
    nodeA.Id = "node_A";
    RuntimePin pinAOut;
    pinAOut.Id = "pin_A_out";
    pinAOut.Name = Pins::Exec;
    pinAOut.Type = Pins::Exec;
    pinAOut.Links.push_back({ "node_B", Pins::Exec });
    nodeA.OutputPins.push_back(pinAOut);

    RuntimeNode nodeB;
    nodeB.Id = "node_B";
    RuntimePin pinBOut;
    pinBOut.Id = "pin_B_out";
    pinBOut.Name = Pins::Exec;
    pinBOut.Type = Pins::Exec;
    pinBOut.Links.push_back({ "node_A", Pins::Exec });
    nodeB.OutputPins.push_back(pinBOut);

    graph.Nodes[nodeA.Id] = nodeA;
    graph.Nodes[nodeB.Id] = nodeB;

    EXPECT_TRUE(graph.HasCycle(&graph.Nodes["node_A"]));
    EXPECT_TRUE(graph.HasCycle(&graph.Nodes["node_B"]));
}

// ═══════════════════════════════════════════════════════════════
//  4. Ref & WeakRef Concurrency and Lifetime Tests
// ═══════════════════════════════════════════════════════════════

namespace {
    class TestRefCountedNode : public Engivix::RefCounted {
    public:
        int Value = 123;
        ~TestRefCountedNode() override = default;
    };
}

TEST(RefInfrastructureTests, WeakRefLockDuringDestruction) {
    using namespace Engivix;
    for (int iter = 0; iter < 500; ++iter) {
        Ref<TestRefCountedNode> strong = CreateRef<TestRefCountedNode>();
        WeakRef<TestRefCountedNode> weak = strong;
        std::atomic<bool> start{false};
        std::atomic<bool> done{false};

        std::thread t([&]() {
            while (!start.load(std::memory_order_acquire)) {}
            while (!done.load(std::memory_order_acquire)) {
                Ref<TestRefCountedNode> locked = weak.Lock();
                if (locked) {
                    EXPECT_EQ(locked->Value, 123);
                }
            }
        });

        start.store(true, std::memory_order_release);
        strong.Reset(); // Drop last strong reference concurrently with weak.Lock()
        done.store(true, std::memory_order_release);
        t.join();

        EXPECT_TRUE(weak.IsExpired());
        EXPECT_FALSE(weak.Lock());
    }
}

TEST(RefInfrastructureTests, WeakRefAliasingAssignment) {
    using namespace Engivix;
    Ref<TestRefCountedNode> strong = CreateRef<TestRefCountedNode>();
    WeakRef<TestRefCountedNode> w1 = strong;
    WeakRef<TestRefCountedNode> w2 = w1;

    // Self-assignment
    w1 = w1;
    EXPECT_FALSE(w1.IsExpired());
    EXPECT_TRUE(w1.Lock());

    // Aliasing assignment
    w1 = w2;
    EXPECT_FALSE(w1.IsExpired());

    // Release strong
    strong.Reset();
    EXPECT_TRUE(w1.IsExpired());
    EXPECT_TRUE(w2.IsExpired());

    w1 = w2;
    EXPECT_TRUE(w1.IsExpired());
}

// ═══════════════════════════════════════════════════════════════
//  5. FrameAlloc Reinitialization Tests
// ═══════════════════════════════════════════════════════════════

TEST(FrameAllocInfrastructureTests, ReinitializationPreservesThreadArenas) {
    using namespace Engivix;
    FrameAlloc::Init(1024 * 1024);
    void* p1 = FrameAlloc::Alloc(128);
    EXPECT_NE(p1, nullptr);

    FrameAlloc::Shutdown();

    // Re-initialize with new capacity
    FrameAlloc::Init(2 * 1024 * 1024);
    void* p2 = FrameAlloc::Alloc(256);
    EXPECT_NE(p2, nullptr);

    FrameAlloc::Shutdown();
}

// ═══════════════════════════════════════════════════════════════
//  6. EventBus Thread Safety & Re-entrancy Tests
// ═══════════════════════════════════════════════════════════════

namespace {
    struct InfrastructureTestEvent : public Engivix::Event {
        int Payload = 0;
        virtual Engivix::EventType GetEventType() const override { return Engivix::EventType::None; }
        virtual const char* GetName() const override { return "InfrastructureTestEvent"; }
        virtual Engivix::EventCategory GetCategoryFlags() const override { return Engivix::EventCategory::None; }
        virtual std::unique_ptr<Engivix::Event> Clone() const override { return std::make_unique<InfrastructureTestEvent>(*this); }
    };

    class EventBusListener {
    public:
        std::atomic<int> ReceivedCount{0};
        void OnEvent(const InfrastructureTestEvent& e) {
            ReceivedCount.fetch_add(1, std::memory_order_relaxed);
        }
    };
}

TEST(EventBusInfrastructureTests, ConcurrentPublishAndEnqueue) {
    using namespace Engivix;
    EventBus bus;
    EventBusListener listener;
    bus.Subscribe<InfrastructureTestEvent, &EventBusListener::OnEvent>(&listener);

    constexpr int ThreadCount = 4;
    constexpr int EventsPerThread = 200;
    std::vector<std::thread> threads;

    for (int t = 0; t < ThreadCount; ++t) {
        threads.emplace_back([&bus, t]() {
            for (int i = 0; i < EventsPerThread; ++i) {
                InfrastructureTestEvent e;
                e.Payload = i;
                if ((i + t) % 2 == 0) {
                    bus.Publish(e);
                } else {
                    bus.Enqueue(e);
                }
            }
        });
    }

    for (auto& th : threads) {
        th.join();
    }

    bus.Update();
    EXPECT_EQ(listener.ReceivedCount.load(), ThreadCount * EventsPerThread);
    bus.Unsubscribe<InfrastructureTestEvent, &EventBusListener::OnEvent>(&listener);
}

// ═══════════════════════════════════════════════════════════════
//  7. VFS Mount Prefix Boundary Tests
// ═══════════════════════════════════════════════════════════════

TEST(VFSInfrastructureTests, MountPrefixBoundaryMatching) {
    using namespace Engivix;
    VFS::Init();
    std::string tempDir = (std::filesystem::temp_directory_path() / "eng_vfs_boundary_test").string();
    std::filesystem::create_directories(tempDir);

    VFS::Mount("assets", tempDir);

    // "assets/sub/file.txt" should match and resolve inside tempDir
    std::string resolvedValid = VFS::Resolve("assets/sub/file.txt");
    EXPECT_FALSE(resolvedValid.empty());
    EXPECT_NE(resolvedValid.find("eng_vfs_boundary_test"), std::string::npos);

    // "assets_extra/file.txt" MUST NOT match the "assets" mount
    std::string resolvedExtra = VFS::Resolve("assets_extra/file.txt");
    EXPECT_EQ(resolvedExtra.find("eng_vfs_boundary_test"), std::string::npos);

    VFS::Unmount("assets");
    std::filesystem::remove_all(tempDir);
}

TEST(VFSInfrastructureTests, PathTraversalSecurityAndSandboxing) {
    using namespace Engivix;
    VFS::Init();

    // 1. Path traversal via relative '..' escaping root must be blocked in Resolve
    std::string maliciousRel = "../../../../../../../../../Windows/System32/cmd.exe";
    std::string resolvedRel = VFS::Resolve(maliciousRel);
    EXPECT_TRUE(resolvedRel.empty());

    // 2. Absolute path outside project root and mounts must be blocked in Resolve
#if defined(_WIN32)
    std::string maliciousAbs = "C:/Windows/System32/cmd.exe";
#else
    std::string maliciousAbs = "/etc/passwd";
#endif
    std::string resolvedAbs = VFS::Resolve(maliciousAbs);
    EXPECT_TRUE(resolvedAbs.empty());

    // 3. ReadFile with traversal path must return empty and not leak data
    auto dataRel = VFS::ReadFile(maliciousRel);
    EXPECT_TRUE(dataRel.empty());

    auto dataAbs = VFS::ReadFile(maliciousAbs);
    EXPECT_TRUE(dataAbs.empty());

    // 4. Exists with traversal path outside sandbox must return false
    EXPECT_FALSE(VFS::Exists(maliciousRel));
    EXPECT_FALSE(VFS::Exists(maliciousAbs));
}

TEST(VFSInfrastructureTests, ActiveProjectRootSandboxingAndResolution) {
    using namespace Engivix;
    VFS::Init();

    std::string tempProjectDir = (std::filesystem::temp_directory_path() / "eng_vfs_project_test").string();
    std::filesystem::create_directories(tempProjectDir + "/Content/Materials");
    std::string matPath = tempProjectDir + "/Content/Materials/test_mat.exmat";
    {
        std::ofstream out(matPath);
        out << "{\"Name\": \"TestMaterial\"}";
    }

    // 1. Without active project set or mounted, external file is blocked by sandbox
    EXPECT_TRUE(VFS::Resolve(matPath).empty());
    EXPECT_TRUE(VFS::ReadFile(matPath).empty());
    EXPECT_FALSE(VFS::Exists(matPath));

    // 2. Set active project root and mount Content
    VFS::SetActiveProjectRoot(tempProjectDir);
    VFS::Mount("Content", tempProjectDir + "/Content");

    EXPECT_EQ(VFS::GetActiveProjectRoot(), std::filesystem::absolute(tempProjectDir).lexically_normal().string());

    // Absolute path within active project is now allowed and resolved
    std::string resolvedAbs = VFS::Resolve(matPath);
    EXPECT_FALSE(resolvedAbs.empty());
    EXPECT_TRUE(VFS::Exists(matPath));
    auto data = VFS::ReadFile(matPath);
    EXPECT_FALSE(data.empty());

    // Virtual path through Content mount is also resolved
    std::string resolvedVirt = VFS::Resolve("Content/Materials/test_mat.exmat");
    EXPECT_FALSE(resolvedVirt.empty());
    EXPECT_TRUE(VFS::Exists("Content/Materials/test_mat.exmat"));

    // 3. Traversal outside active project root is still blocked
#if defined(_WIN32)
    std::string outsideMalicious = "C:/Windows/System32/cmd.exe";
#else
    std::string outsideMalicious = "/etc/passwd";
#endif
    EXPECT_TRUE(VFS::Resolve(outsideMalicious).empty());
    EXPECT_FALSE(VFS::Exists(outsideMalicious));

    // Cleanup
    VFS::Unmount("Content");
    VFS::SetActiveProjectRoot("");
    std::error_code ec;
    std::filesystem::remove_all(tempProjectDir, ec);
}

TEST(VFSInfrastructureTests, PakMountAndO1Lookups) {
    using namespace Engivix;
    VFS::Init();

    std::string tempDir = (std::filesystem::temp_directory_path() / "eng_vfs_pak_test").string();
    std::filesystem::create_directories(tempDir);
    std::string pakPath = (std::filesystem::path(tempDir) / "test_archive.pak").string();

    struct TestPakHeader {
        char Magic[4] = {'E', 'P', 'A', 'K'};
        uint32_t Version = 1;
        uint32_t FileCount = 3;
    };

    std::string content1 = "precision highp float;\nvoid main() { gl_FragColor = vec4(1.0); }";
    std::string content2 = "PNG_FAKE_IMAGE_DATA_1234567890";
    std::string content3 = "v 0.0 1.0 0.0\nv 1.0 0.0 0.0\nv 0.0 0.0 1.0";

    std::vector<PakEntry> entries(3);
    std::memset(entries.data(), 0, sizeof(PakEntry) * 3);

    std::strncpy(entries[0].Path, "shaders/test.glsl", sizeof(entries[0].Path) - 1);
    entries[0].Size = content1.size();

    std::strncpy(entries[1].Path, "textures/test.png", sizeof(entries[1].Path) - 1);
    entries[1].Size = content2.size();

    std::strncpy(entries[2].Path, "models/triangle.obj", sizeof(entries[2].Path) - 1);
    entries[2].Size = content3.size();

    uint64_t dataOffset = sizeof(TestPakHeader) + sizeof(PakEntry) * 3;
    entries[0].Offset = dataOffset;
    entries[1].Offset = entries[0].Offset + entries[0].Size;
    entries[2].Offset = entries[1].Offset + entries[1].Size;

    {
        std::ofstream out(pakPath, std::ios::binary);
        ASSERT_TRUE(out.is_open());
        TestPakHeader header;
        out.write(reinterpret_cast<const char*>(&header), sizeof(TestPakHeader));
        out.write(reinterpret_cast<const char*>(entries.data()), sizeof(PakEntry) * 3);
        out.write(content1.data(), content1.size());
        out.write(content2.data(), content2.size());
        out.write(content3.data(), content3.size());
        out.close();
    }

    VFS::MountPak("game_data", pakPath);

    // Verify O(1) hash lookups read correctly
    auto read1 = VFS::ReadFile("game_data/shaders/test.glsl");
    std::string readStr1(read1.begin(), read1.end());
    EXPECT_EQ(readStr1, content1);

    auto read2 = VFS::ReadFile("game_data/textures/test.png");
    std::string readStr2(read2.begin(), read2.end());
    EXPECT_EQ(readStr2, content2);

    auto read3 = VFS::ReadFile("game_data/models/triangle.obj");
    std::string readStr3(read3.begin(), read3.end());
    EXPECT_EQ(readStr3, content3);

    // Verify non-existent file returns empty
    auto readMissing = VFS::ReadFile("game_data/not_real.txt");
    EXPECT_TRUE(readMissing.empty());

    // Verify unmount cleans up
    VFS::Unmount("game_data");
    auto readAfterUnmount = VFS::ReadFile("game_data/shaders/test.glsl");
    EXPECT_TRUE(readAfterUnmount.empty());

    std::filesystem::remove_all(tempDir);
}

TEST(VFSInfrastructureTests, MultiChunkPakStreamingVerification) {
    using namespace Engivix;
    VFS::Init();

    std::string tempDir = (std::filesystem::temp_directory_path() / "eng_vfs_chunk_test").string();
    std::filesystem::create_directories(tempDir);
    std::string pakPath = (std::filesystem::path(tempDir) / "chunked.pak").string();

    struct TestPakHeader {
        char Magic[4] = {'E', 'P', 'A', 'K'};
        uint32_t Version = 1;
        uint32_t FileCount = 1;
    };

    // 200 KB pattern data spanning multiple 64 KB chunks
    constexpr size_t LargeSize = 200 * 1024;
    std::vector<uint8_t> largeContent(LargeSize);
    for (size_t i = 0; i < LargeSize; ++i) {
        largeContent[i] = static_cast<uint8_t>(i % 256);
    }

    PakEntry entry;
    std::memset(&entry, 0, sizeof(PakEntry));
    std::strncpy(entry.Path, "large_data.bin", sizeof(entry.Path) - 1);
    entry.Offset = sizeof(TestPakHeader) + sizeof(PakEntry);
    entry.Size = LargeSize;

    {
        std::ofstream out(pakPath, std::ios::binary);
        ASSERT_TRUE(out.is_open());
        TestPakHeader header;
        out.write(reinterpret_cast<const char*>(&header), sizeof(TestPakHeader));
        out.write(reinterpret_cast<const char*>(&entry), sizeof(PakEntry));

        // Simulate streaming in 64 KB chunks
        constexpr size_t ChunkSize = 64 * 1024;
        size_t written = 0;
        while (written < LargeSize) {
            size_t toWrite = std::min(ChunkSize, LargeSize - written);
            out.write(reinterpret_cast<const char*>(largeContent.data() + written), toWrite);
            written += toWrite;
        }
        out.close();
    }

    VFS::MountPak("chunked_mount", pakPath);

    auto readData = VFS::ReadFile("chunked_mount/large_data.bin");
    ASSERT_EQ(readData.size(), LargeSize);
    EXPECT_EQ(readData, largeContent);

    VFS::Unmount("chunked_mount");
    std::filesystem::remove_all(tempDir);
}

// ═══════════════════════════════════════════════════════════════
//  8. CommandHistory Tests
// ═══════════════════════════════════════════════════════════════

TEST(CommandHistoryInfrastructureTests, NullCommandAndClearNotification) {
    using namespace Engivix;
    CommandHistory history;
    bool notified = false;
    history.SetHistoryChangedCallback([&]() {
        notified = true;
    });

    // Null execute must be safe and not crash
    history.Execute(nullptr);
    EXPECT_EQ(history.UndoCount(), 0);

    // Normal command
    int val = 0;
    auto cmd = std::make_shared<LambdaCommand>([&]() { val = 10; }, [&]() { val = 0; });
    history.Execute(cmd);
    EXPECT_EQ(history.UndoCount(), 1);
    EXPECT_EQ(val, 10);

    // Clear history must trigger notification
    notified = false;
    history.ClearHistory();
    EXPECT_EQ(history.UndoCount(), 0);
    EXPECT_TRUE(notified);
}

// ═══════════════════════════════════════════════════════════════
//  9. SystemGraph DAG Scheduling & Inversion Prevention Tests
// ═══════════════════════════════════════════════════════════════

TEST(SystemGraphInfrastructureTests, DependencyOrderPreservedAcrossBatches) {
    using namespace Engivix;
    SystemGraph graph;
    std::vector<int> executionLog;

    // System A (0): writes "A"
    graph.AddSystem("SystemA", {}, { "ResourceA" }, [&]() {
        executionLog.push_back(1);
    });

    // System B (1): reads "A", writes "B" (depends on A)
    graph.AddSystem("SystemB", { "ResourceA" }, { "ResourceB" }, [&]() {
        executionLog.push_back(2);
    });

    // System C (2): reads "B" (depends on B)
    graph.AddSystem("SystemC", { "ResourceB" }, {}, [&]() {
        executionLog.push_back(3);
    });

    // System D (3): writes "D" (independent, should co-run in Batch 1!)
    graph.AddSystem("SystemD", {}, { "ResourceD" }, [&]() {
        executionLog.push_back(4);
    });

    EXPECT_EQ(graph.GetSystemCount(), 4);
    EXPECT_EQ(graph.GetBatchCount(), 3); // Batch 1: A & D, Batch 2: B, Batch 3: C

    graph.Execute();

    ASSERT_EQ(executionLog.size(), 4);

    // Verify System C NEVER ran before System B, and System B NEVER ran before System A
    auto itA = std::find(executionLog.begin(), executionLog.end(), 1);
    auto itB = std::find(executionLog.begin(), executionLog.end(), 2);
    auto itC = std::find(executionLog.begin(), executionLog.end(), 3);

    ASSERT_NE(itA, executionLog.end());
    ASSERT_NE(itB, executionLog.end());
    ASSERT_NE(itC, executionLog.end());

    EXPECT_LT(std::distance(executionLog.begin(), itA), std::distance(executionLog.begin(), itB));
    EXPECT_LT(std::distance(executionLog.begin(), itB), std::distance(executionLog.begin(), itC));
}

// ═══════════════════════════════════════════════════════════════
//  10. MessageQueue Deferred Execution Tests
// ═══════════════════════════════════════════════════════════════

TEST(MessageQueueInfrastructureTests, DeferredFlushAndTaskExecution) {
    using namespace Engivix;
    MessageQueue queue;
    int accumulator = 0;

    queue.Push([&accumulator]() { accumulator += 10; });
    queue.Push([&accumulator]() { accumulator *= 2; });

    EXPECT_EQ(queue.GetPendingCount(), 2);
    EXPECT_EQ(accumulator, 0);

    queue.Flush();
    EXPECT_EQ(queue.GetPendingCount(), 0);
    EXPECT_EQ(accumulator, 20); // (0 + 10) * 2 = 20
}

// ═══════════════════════════════════════════════════════════════
//  12. RIDOwner Resource ID Lifetime Tests
// ═══════════════════════════════════════════════════════════════

struct TestResource {
    std::string Name;
};

TEST(RIDOwnerInfrastructureTests, AllocationLookupAndFree) {
    using namespace Engivix;
    RIDOwner<TestResource> owner;

    auto res1 = std::make_shared<TestResource>("Texture");
    auto res2 = std::make_shared<TestResource>("Shader");

    RID rid1 = owner.Allocate(res1);
    RID rid2 = owner.Allocate(res2);

    EXPECT_TRUE(rid1.IsValid());
    EXPECT_TRUE(rid2.IsValid());
    EXPECT_NE(rid1, rid2);

    EXPECT_EQ(owner.Get(rid1)->Name, "Texture");
    EXPECT_EQ(owner.Get(rid2)->Name, "Shader");

    owner.Free(rid1);
    EXPECT_EQ(owner.Get(rid1), nullptr);
    EXPECT_NE(owner.Get(rid2), nullptr);

    owner.Clear();
    EXPECT_EQ(owner.Get(rid2), nullptr);
}

// ═══════════════════════════════════════════════════════════════
//  13. AssetManager LRU Eviction & State Reset Tests
// ═══════════════════════════════════════════════════════════════

TEST(AssetManagerInfrastructureTests, CollectUnusedAssetsMultiItemEviction) {
    using namespace Engivix;
    AssetManager::Clear();

    // Create 3 temporary material files
    std::string path1 = "./test_infra_mat1.exmat";
    std::string path2 = "./test_infra_mat2.exmat";
    std::string path3 = "./test_infra_mat3.exmat";

    nlohmann::json matJson = { { "AlbedoColor", { 1.0f, 1.0f, 1.0f, 1.0f } } };
    { std::ofstream f1(path1); f1 << matJson.dump(); }
    { std::ofstream f2(path2); f2 << matJson.dump(); }
    { std::ofstream f3(path3); f3 << matJson.dump(); }

    AssetHandle h1 = 8101;
    AssetHandle h2 = 8102;
    AssetHandle h3 = 8103;

    AssetManager::ImportAsset(h1, path1);
    AssetManager::ImportAsset(h2, path2);
    AssetManager::ImportAsset(h3, path3);

    {
        // Load all three assets
        auto m1 = AssetManager::GetMaterial(h1);
        auto m2 = AssetManager::GetMaterial(h2);
        auto m3 = AssetManager::GetMaterial(h3);
        ASSERT_NE(m1, nullptr);
        ASSERT_NE(m2, nullptr);
        ASSERT_NE(m3, nullptr);
        EXPECT_EQ(AssetManager::GetLoadedAssetCount(), 3);
    }
    // Local refs out of scope: refcounts are all <= 1

    std::vector<AssetHandle> releasedHandles;
    AssetManager::RegisterOnAssetReleased([&releasedHandles](AssetHandle h) {
        releasedHandles.push_back(h);
    });

    // Collect unused assets - MUST evict all 3 without reverse-iterator invalidation!
    size_t evicted = AssetManager::CollectUnusedAssets();
    EXPECT_EQ(evicted, 3);
    EXPECT_EQ(AssetManager::GetLoadedAssetCount(), 0);
    EXPECT_EQ(releasedHandles.size(), 3);

    // Clean up files
    std::error_code ec;
    std::filesystem::remove(path1, ec);
    std::filesystem::remove(path2, ec);
    std::filesystem::remove(path3, ec);
    AssetManager::Clear();
}

TEST(AssetManagerInfrastructureTests, RecordAccessTailLockedBypass) {
    using namespace Engivix;
    AssetManager::Clear();
    AssetManager::SetCacheCapacity(2);

    std::string pathA = "./test_infra_locked_A.exmat";
    std::string pathB = "./test_infra_locked_B.exmat";
    std::string pathC = "./test_infra_locked_C.exmat";

    nlohmann::json matJson = { { "AlbedoColor", { 1.0f, 1.0f, 1.0f, 1.0f } } };
    { std::ofstream fA(pathA); fA << matJson.dump(); }
    { std::ofstream fB(pathB); fB << matJson.dump(); }
    { std::ofstream fC(pathC); fC << matJson.dump(); }

    AssetHandle hA = 8201;
    AssetHandle hB = 8202;
    AssetHandle hC = 8203;

    AssetManager::ImportAsset(hA, pathA);
    AssetManager::ImportAsset(hB, pathB);
    AssetManager::ImportAsset(hC, pathC);

    // Load A and lock it
    {
        auto mA = AssetManager::GetMaterial(hA);
        ASSERT_NE(mA, nullptr);
    }
    AssetManager::LockAsset(hA);
    EXPECT_TRUE(AssetManager::IsAssetLocked(hA));

    // Load B (capacity reached: 2 assets [B, A(locked)])
    {
        auto mB = AssetManager::GetMaterial(hB);
        ASSERT_NE(mB, nullptr);
    }
    EXPECT_EQ(AssetManager::GetLoadedAssetCount(), 2);

    // Load C (exceeds capacity 2: cache now has [C, B, A(locked)])
    // The tail is A which is LOCKED. RecordAccess must NOT break immediately;
    // it must bypass A and evict B (unlocked and unreferenced)!
    {
        auto mC = AssetManager::GetMaterial(hC);
        ASSERT_NE(mC, nullptr);
    }

    // Verify cache size stayed at capacity 2
    EXPECT_EQ(AssetManager::GetLoadedAssetCount(), 2);

    // Verify A (locked) is still cached
    EXPECT_TRUE(AssetManager::IsAssetLocked(hA));

    // Clean up
    std::error_code ec;
    std::filesystem::remove(pathA, ec);
    std::filesystem::remove(pathB, ec);
    std::filesystem::remove(pathC, ec);
    AssetManager::Clear();
}

TEST(AssetManagerInfrastructureTests, ClearResetsQueuesAndProgress) {
    using namespace Engivix;
    AssetHandle mockHandle = 8301;
    AssetManager::MockLoadingState(mockHandle, true, 0.45f);

    EXPECT_TRUE(AssetManager::IsLoading(mockHandle));
    EXPECT_NEAR(AssetManager::GetLoadingProgress(mockHandle), 0.45f, 0.01f);

    AssetManager::Clear();

    EXPECT_FALSE(AssetManager::IsLoading(mockHandle));
    EXPECT_NEAR(AssetManager::GetLoadingProgress(mockHandle), 1.0f, 0.01f);
}

// ═══════════════════════════════════════════════════════════════
//  14. LayoutManager WeakRef Stability Tests
// ═══════════════════════════════════════════════════════════════

class MockInfraWidget : public Engivix::UI::SWidget {
public:
    MockInfraWidget() : SWidget() {}
    virtual glm::vec2 computeDesiredSize() const override {
        return {100.0f, 50.0f};
    }
    virtual void onArrangeChildren(const Engivix::UI::Geometry& allottedGeometry) override {}
};

TEST(LayoutManagerInfrastructureTests, ExpiredWeakRefHandlingInDirtySet) {
    using namespace Engivix::UI;
    auto& lm = LayoutManager::get();

    auto widget1 = CreateRef<MockInfraWidget>();
    auto widget2 = CreateRef<MockInfraWidget>();
    auto widget3 = CreateRef<MockInfraWidget>();

    lm.invalidateLayout(widget1);
    lm.invalidateLayout(widget2);
    lm.invalidateLayout(widget3);

    // Destroy widget1 and widget2 before processLayout: their WeakRefs expire!
    widget1.reset();
    widget2.reset();

    // processLayout must execute cleanly without hash mutation crash or STL assertion failure
    EXPECT_NO_THROW({
        lm.processLayout();
    });
}

// ═══════════════════════════════════════════════════════════════
//  15. InputRouter Pressed State & Drag Cleanup Tests
// ═══════════════════════════════════════════════════════════════

TEST(InputRouterInfrastructureTests, PressedStateCleanedUpOnCaptureReleaseAndDragCancel) {
    using namespace Engivix::UI;
    FInputRouter router;
    auto widget = CreateRef<MockInfraWidget>();

    // Force capture
    router.forceCaptureMouse(widget, {50.0f, 50.0f});
    EXPECT_EQ(router.getPressedWidget(), widget);
    EXPECT_TRUE(widget->isPressed());

    // Release mouse capture - must reset pressed widget and pressed visual flag
    router.releaseMouse();
    EXPECT_EQ(router.getPressedWidget(), nullptr);
    EXPECT_FALSE(widget->isPressed());

    // Force capture again and release via mouse button up
    router.forceCaptureMouse(widget, {50.0f, 50.0f});
    EXPECT_EQ(router.getPressedWidget(), widget);
    EXPECT_TRUE(widget->isPressed());

    router.onMouseButtonUp(EKeys::LeftMouseButton, {50.0f, 50.0f});
    EXPECT_EQ(router.getPressedWidget(), nullptr);
    EXPECT_FALSE(widget->isPressed());
}

// ═══════════════════════════════════════════════════════════════
//  16. EventBus Robustness Tests
// ═══════════════════════════════════════════════════════════════

TEST(EventBusInfrastructureTests, PrioritizedEventComparatorNullSafety) {
    using namespace Engivix;
    PrioritizedEvent ev1{ nullptr, 1 };
    PrioritizedEvent ev2{ nullptr, 2 };

    // Comparing two null events must not crash
    EXPECT_FALSE(ev1 < ev2);
    EXPECT_FALSE(ev2 < ev1);

    auto validEvent = std::make_unique<MouseMovedEvent>(10.0f, 20.0f);
    PrioritizedEvent evValid{ std::move(validEvent), 3 };

    EXPECT_TRUE(ev1 < evValid);
    EXPECT_FALSE(evValid < ev1);
}

TEST(EventBusInfrastructureTests, ReUpdateLoopPumpsAllQueuedEvents) {
    using namespace Engivix;
    EventBus bus;

    struct TestListener {
        int count = 0;
        void OnMouseMove(const MouseMovedEvent& e) {
            count++;
        }
    };

    TestListener listener;
    bus.Subscribe<MouseMovedEvent, &TestListener::OnMouseMove>(&listener);

    for (int i = 0; i < 20; ++i) {
        bus.Enqueue(MouseMovedEvent((float)i, (float)i * 2.0f));
    }

    bus.Update();
    EXPECT_EQ(listener.count, 20);
}

// ═══════════════════════════════════════════════════════════════
//  17. Scene Duplication & Hierarchy Robustness Tests
// ═══════════════════════════════════════════════════════════════

TEST(SceneInfrastructureTests, CopyEntityToDuplicateComponentSafety) {
    using namespace Engivix;
    auto scene = std::make_shared<Scene>();

    Entity e1 = scene->CreateEntity();
    e1.GetComponent<TagComponent>().Tag = "SourceEntity";
    e1.GetComponent<TransformComponent>().Translation = glm::vec3(1.0f, 2.0f, 3.0f);

    // Duplicate entity: dst is created with default Transform and Tag components,
    // and CopyEntityTo must replace them without EnTT assert or sparse-set corruption
    Entity e2 = scene->DuplicateEntity(e1);

    EXPECT_TRUE(e2.IsValid());
    EXPECT_EQ(e2.GetComponent<TransformComponent>().Translation, glm::vec3(1.0f, 2.0f, 3.0f));
    EXPECT_EQ(e2.GetComponent<TagComponent>().Tag, "SourceEntity (Copy)");
}

TEST(SceneInfrastructureTests, UnparentEntityWithInvalidParentHandle) {
    using namespace Engivix;
    auto scene = std::make_shared<Scene>();

    Entity child = scene->CreateEntity();
    auto& rc = child.AddComponent<RelationshipComponent>();
    // Set Parent to an entity ID that is NOT in the registry
    rc.Parent = static_cast<entt::entity>(99999);

    // UnparentEntity must handle invalid parent gracefully without crashing
    EXPECT_NO_THROW({
        scene->UnparentEntity(child);
    });

    EXPECT_TRUE(child.GetComponent<RelationshipComponent>().Parent == entt::null);
}

// ═══════════════════════════════════════════════════════════════
//  18. SceneSerializer Hierarchy Resilience Tests
// ═══════════════════════════════════════════════════════════════

TEST(SceneSerializerInfrastructureTests, UnknownParentIdResolvesToNull) {
    using namespace Engivix;
    auto scene = std::make_shared<Scene>();

    // Build a scene JSON with an unknown parent entity ID (e.g. 88888)
    nlohmann::json sceneJson;
    sceneJson["Version"] = 2;
    sceneJson["type"] = "Level";
    sceneJson["entities"] = nlohmann::json::array({
        {
            { "entity", 1 },
            { "TagComponent", { { "Tag", "ChildEntity" } } },
            { "RelationshipComponent", {
                { "Parent", 88888 }, // Non-existent parent
                { "FirstChild", (uint32_t)entt::null },
                { "PrevSibling", (uint32_t)entt::null },
                { "NextSibling", (uint32_t)entt::null }
            }}
        }
    });

    std::string testPath = (std::filesystem::temp_directory_path() / "test_unknown_parent.exlvl").string();
    {
        std::ofstream out(testPath);
        out << sceneJson.dump();
    }

    SceneSerializer serializer(scene);
    bool success = serializer.Deserialize(testPath);
    EXPECT_TRUE(success);

    Entity loadedChild = scene->FindEntityByTag("ChildEntity");
    ASSERT_TRUE(loadedChild.IsValid());
    ASSERT_TRUE(loadedChild.HasComponent<RelationshipComponent>());

    // Unknown parent must resolve to entt::null, NOT entity 0
    EXPECT_TRUE(loadedChild.GetComponent<RelationshipComponent>().Parent == entt::null);

    std::filesystem::remove(testPath);
}

// ═══════════════════════════════════════════════════════════════
//  19. SystemGraph Serial Fallback Tests
// ═══════════════════════════════════════════════════════════════

TEST(SystemGraphInfrastructureTests, ExecutesWithoutTaskScheduler) {
    using namespace Engivix;
    SystemGraph graph;
    int execOrder = 0;
    int sys1Order = -1;
    int sys2Order = -1;

    graph.AddSystem("Sys1", {}, {"resA"}, [&]() {
        sys1Order = ++execOrder;
    });

    graph.AddSystem("Sys2", {"resA"}, {}, [&]() {
        sys2Order = ++execOrder;
    });

    EXPECT_NO_THROW({
        graph.Execute();
    });

    EXPECT_EQ(sys1Order, 1);
    EXPECT_EQ(sys2Order, 2);
}

// ═══════════════════════════════════════════════════════════════
//  20. Archive Directory Auto-Creation Tests
// ═══════════════════════════════════════════════════════════════

TEST(ArchiveInfrastructureTests, AutoCreatesNestedParentDirectoriesOnSave) {
    using namespace Engivix;
    auto nestedDir = std::filesystem::temp_directory_path() / "EngivixArchiveTest" / "SubFolder" / "DeepFolder";
    std::filesystem::remove_all(std::filesystem::temp_directory_path() / "EngivixArchiveTest");

    std::string filePath = (nestedDir / "archive_test.json").string();
    auto ar = Archive::OpenWrite(filePath);
    ASSERT_NE(ar, nullptr);

    ar->Write("TestKey", std::string("TestValue"));
    bool saved = ar->Save();

    EXPECT_TRUE(saved);
    EXPECT_TRUE(std::filesystem::exists(filePath));

    // Verify reading back
    auto readAr = Archive::OpenRead(filePath);
    ASSERT_NE(readAr, nullptr);
    std::string val;
    readAr->Read("TestKey", val);
    EXPECT_EQ(val, "TestValue");

    std::filesystem::remove_all(std::filesystem::temp_directory_path() / "EngivixArchiveTest");
}

// ═══════════════════════════════════════════════════════════════
//  21. UUID Non-Zero Guarantee Tests
// ═══════════════════════════════════════════════════════════════

TEST(UUIDInfrastructureTests, NeverGeneratesZero) {
    for (int i = 0; i < 10000; ++i) {
        Engivix::UUID id;
        EXPECT_NE((uint64_t)id, 0ULL);
    }
}

// ═══════════════════════════════════════════════════════════════
//  22. DynamicLibrary Safe Operations Tests
// ═══════════════════════════════════════════════════════════════

TEST(DynamicLibraryInfrastructureTests, NonExistentLibraryFailsGracefully) {
    using namespace Engivix;
    DynamicLibrary lib;
    EXPECT_FALSE(lib.IsLoaded());
    EXPECT_FALSE(lib.Load("non_existent_library_12345.dll"));
    EXPECT_FALSE(lib.IsLoaded());
    EXPECT_FALSE(lib.NeedsReload());
    EXPECT_NO_THROW({
        lib.CaptureWriteTime();
    });
}

// ═══════════════════════════════════════════════════════════════
//  23. Default Material & Grid Texture Parity Tests (UE5 Style)
// ═══════════════════════════════════════════════════════════════

TEST(MaterialInfrastructureTests, MaterialDataSetDefaultsHasGridTexture) {
    using namespace Engivix;
    MaterialData mat;
    mat.SetDefaults();

    EXPECT_EQ(mat.BlendMode, EBlendMode::Opaque);
    EXPECT_EQ(mat.ShadingModel, EShadingModel::DefaultLit);
    EXPECT_NEAR(mat.GetScalar("Roughness"), 0.6f, 0.001f);
    EXPECT_NEAR(mat.GetScalar("Metallic"), 0.0f, 0.001f);
    EXPECT_NEAR(mat.GetScalar("Opacity"), 1.0f, 0.001f);

    glm::vec4 albedo = mat.GetColor("AlbedoColor");
    EXPECT_NEAR(albedo.r, 1.0f, 0.001f);
    EXPECT_NEAR(albedo.g, 1.0f, 0.001f);
    EXPECT_NEAR(albedo.b, 1.0f, 0.001f);
    EXPECT_NEAR(albedo.a, 1.0f, 0.001f);

    // AlbedoMap must not be null: it must point to the default grid texture
    EXPECT_TRUE(mat.HasParameter("AlbedoMap"));
    AssetHandle gridHandle = mat.GetTexture("AlbedoMap");
    EXPECT_NE(gridHandle, AssetHandle(0));
}

TEST(MaterialInfrastructureTests, AssetManagerIsAssetLoadedStatus) {
    using namespace Engivix;
    EXPECT_FALSE(AssetManager::IsAssetLoaded(0));
    EXPECT_FALSE(AssetManager::IsAssetLoaded(999999999ULL));

    // Inject mock asset and verify
    AssetHandle mockH = 8401;
    auto mockAsset = CreateRef<MaterialAsset>();
    AssetManager::AddAssetToCache(mockH, mockAsset);

    EXPECT_TRUE(AssetManager::IsAssetLoaded(mockH));
}

TEST(MaterialInfrastructureTests, DefaultMaterialAssetHasGridTextureParameter) {
    using namespace Engivix;
    std::string matPath = "EngineContent/materials/Default.exmat";
    std::string physicalPath = VFS::Resolve(matPath);

    ASSERT_TRUE(std::filesystem::exists(physicalPath)) << "Default material file not found at: " << physicalPath;
    auto mat = CreateRef<MaterialAsset>();
    bool ok = MaterialSerializer::Deserialize(physicalPath, mat);
    EXPECT_TRUE(ok);
    EXPECT_TRUE(mat->HasParameter("AlbedoMap"));
    EXPECT_NE(mat->GetTexture("AlbedoMap"), AssetHandle(0));
    EXPECT_NEAR(mat->GetScalar("Roughness"), 0.6f, 0.001f);
}

TEST(MaterialInfrastructureTests, DrawCommandDefaultMaterialFallback) {
    using namespace Engivix;
    DrawCommand cmd;
    cmd.MeshHandle = 0;
    cmd.ShaderHandle = 0;
    cmd.MaterialHandle = 0;
    cmd.MaterialPtr = nullptr;

    const MaterialData& mat = cmd.GetMaterial();
    EXPECT_NEAR(mat.GetScalar("Roughness"), 0.6f, 0.001f);
    EXPECT_NEAR(mat.GetScalar("Metallic"), 0.0f, 0.001f);
    EXPECT_TRUE(mat.HasParameter("AlbedoMap"));
    EXPECT_NE(mat.GetTexture("AlbedoMap"), AssetHandle(0));
}

TEST(ScriptEngineTests, LifecycleAndNoDoubleAllocation) {
    using namespace Engivix;

    // Test multiple Init/Shutdown cycles cleanly
    for (int cycle = 0; cycle < 3; ++cycle) {
        ScriptEngine::Init();

        auto& cpp = ScriptEngine::GetCppBackend();
        auto& lua = ScriptEngine::GetLuaBackend();

        // Verify PluginManager built-ins share the exact same backend instance (no double allocation)
        auto& pm = PluginManager::Get();
        auto scriptPlugins = pm.GetPluginsOfType<IScriptPlugin>();
        EXPECT_FALSE(scriptPlugins.empty());

        for (auto* sp : scriptPlugins) {
            std::string name = sp->GetName();
            if (name == "CppScriptBackend") {
                EXPECT_EQ(sp->GetBackend(), &cpp);
            } else if (name == "LuaScriptBackend") {
                EXPECT_EQ(sp->GetBackend(), &lua);
            }
        }

        ScriptEngine::Shutdown();
    }
}

TEST(PhysicsWorld3DTests, RefTargetAndLifecycleIdempotence) {
    using namespace Engivix;

    // Test idempotent init/shutdown cycles with Scene runtime
    for (int i = 0; i < 3; ++i) {
        PhysicsWorld::Init();
        PhysicsWorld3D::Init(); // Idempotent: safe against duplicate calls

        auto scene = std::make_shared<Scene>();
        Entity boxEnt = scene->CreateEntity("Box");
        auto& rb = boxEnt.AddComponent<RigidbodyComponent>();
        rb.Type = RigidbodyComponent::BodyType::Dynamic;
        auto& bc = boxEnt.AddComponent<BoxColliderComponent>();
        bc.Size = { 1.0f, 1.0f, 1.0f };

        Entity sphereEnt = scene->CreateEntity("Sphere");
        auto& rbSphere = sphereEnt.AddComponent<RigidbodyComponent>();
        rbSphere.Type = RigidbodyComponent::BodyType::Static;
        auto& sc = sphereEnt.AddComponent<SphereColliderComponent>();
        sc.Radius = 2.0f;

        Entity capsuleEnt = scene->CreateEntity("Capsule");
        capsuleEnt.AddComponent<CharacterControllerComponent>();
        auto& cc = capsuleEnt.AddComponent<CapsuleColliderComponent>();
        cc.Height = 2.0f;
        cc.Radius = 0.5f;

        scene->OnRuntimeStart();
        EXPECT_NE(scene->GetPhysicsWorld(), nullptr);

        scene->OnUpdateRuntime(0.016f);
        scene->OnRuntimeStop();

        PhysicsWorld::Shutdown();
    }
}

TEST(PhysicsWorld3DTests, StaticCollidersWithoutRigidbodyRegisteredInJolt) {
    using namespace Engivix;
    PhysicsWorld::Init();
    PhysicsWorld3D::Init();

    auto scene = std::make_shared<Scene>();

    // 1. Static Floor Cube with BoxColliderComponent but NO RigidbodyComponent
    Entity floorEnt = scene->CreateEntity("StaticFloor");
    auto& floorTc = floorEnt.GetComponent<TransformComponent>();
    floorTc.Translation = glm::vec3(0.0f, 0.0f, 0.0f);
    auto& bc = floorEnt.AddComponent<BoxColliderComponent>();
    bc.Size = glm::vec3(5.0f, 0.5f, 5.0f);

    scene->OnRuntimeStart();
    auto* pw = scene->GetPhysicsWorld();
    ASSERT_NE(pw, nullptr);

    // Raycast straight down from Y = 5.0f towards Y = 0.0f
    HitResult hit = pw->Raycast(glm::vec3(0.0f, 5.0f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f), 10.0f);
    EXPECT_TRUE(hit.Hit);
    EXPECT_NEAR(hit.Position.y, 0.5f, 0.05f);
    EXPECT_EQ(hit.EntityID, (uint32_t)(entt::entity)floorEnt);

    scene->OnRuntimeStop();
    PhysicsWorld::Shutdown();
}

TEST(PhysicsWorld3DTests, CharacterControllerHeightAndOffsetKeepsFeetOnFloor) {
    using namespace Engivix;
    PhysicsWorld::Init();
    PhysicsWorld3D::Init();

    auto scene = std::make_shared<Scene>();

    // Static Floor with top at Y = 0.5f (half-extent on Y is 0.5f)
    Entity floorEnt = scene->CreateEntity("StaticFloor");
    auto& floorTc = floorEnt.GetComponent<TransformComponent>();
    floorTc.Translation = glm::vec3(0.0f, 0.0f, 0.0f);
    auto& bc = floorEnt.AddComponent<BoxColliderComponent>();
    bc.Size = glm::vec3(10.0f, 0.5f, 10.0f);

    // Player character with feet placed at Y = 0.5f (resting directly on top of floor)
    Entity playerEnt = scene->CreateEntity("Player");
    auto& playerTc = playerEnt.GetComponent<TransformComponent>();
    playerTc.Translation = glm::vec3(0.0f, 0.5f, 0.0f);

    auto& cc = playerEnt.AddComponent<CharacterControllerComponent>();
    cc.Mass = 75.0f;

    auto& cap = playerEnt.AddComponent<CapsuleColliderComponent>();
    cap.Height = 1.8f;
    cap.Radius = 0.4f;
    cap.Offset = glm::vec3(0.0f, 0.9f, 0.0f); // 0.9m offset from feet

    scene->OnRuntimeStart();

    // Step physics multiple times
    for (int i = 0; i < 15; ++i) {
        scene->OnUpdateRuntime(0.016f);
    }

    // Verify player entity feet stay near floor top (Y = 0.5f), NOT floating at Y = 1.4f (0.5 + 0.9)
    float currentY = playerEnt.GetComponent<TransformComponent>().Translation.y;
    EXPECT_NEAR(currentY, 0.5f, 0.15f);

    scene->OnRuntimeStop();
    PhysicsWorld::Shutdown();
}


TEST(PhysicsWorld3DTests, FixedTimestepAccumulatorDeterminismAndSpiralProtection) {
    using namespace Engivix;
    PhysicsWorld::Init();
    PhysicsWorld3D::Init();

    constexpr float fixedDt = 1.0f / 60.0f; // 0.016666667s

    // 1. Scene A: Stepped at exactly 60Hz (fixedDt per update) for 30 steps
    glm::vec3 finalPosA;
    {
        auto sceneA = std::make_shared<Scene>();
        Entity boxA = sceneA->CreateEntity("BoxA");
        auto& tcA = boxA.GetComponent<TransformComponent>();
        tcA.Translation = glm::vec3(0.0f, 20.0f, 0.0f);

        auto& rbA = boxA.AddComponent<RigidbodyComponent>();
        rbA.Type = RigidbodyComponent::BodyType::Dynamic;
        rbA.Mass = 10.0f;

        auto& bcA = boxA.AddComponent<BoxColliderComponent>();
        bcA.Size = glm::vec3(1.0f, 1.0f, 1.0f);

        sceneA->OnRuntimeStart();
        for (int i = 0; i < 30; ++i) {
            sceneA->OnUpdateRuntime(fixedDt);
        }
        finalPosA = boxA.GetComponent<TransformComponent>().Translation;
        sceneA->OnRuntimeStop();
    }

    // Box must have fallen significantly from Y = 20.0f
    EXPECT_LT(finalPosA.y, 19.0f);

    // 2. Scene B: Stepped with variable delta times (alternating 10ms and (2*fixedDt - 10ms))
    // Every pair of frames accumulates exactly 2 * fixedDt, so 15 pairs = exactly 30 fixed steps
    glm::vec3 finalPosB;
    {
        auto sceneB = std::make_shared<Scene>();
        Entity boxB = sceneB->CreateEntity("BoxB");
        auto& tcB = boxB.GetComponent<TransformComponent>();
        tcB.Translation = glm::vec3(0.0f, 20.0f, 0.0f);

        auto& rbB = boxB.AddComponent<RigidbodyComponent>();
        rbB.Type = RigidbodyComponent::BodyType::Dynamic;
        rbB.Mass = 10.0f;

        auto& bcB = boxB.AddComponent<BoxColliderComponent>();
        bcB.Size = glm::vec3(1.0f, 1.0f, 1.0f);

        sceneB->OnRuntimeStart();
        const float dt1 = 0.010f;
        const float dt2 = (2.0f * fixedDt) - dt1; // ~0.023333334f
        for (int i = 0; i < 15; ++i) {
            sceneB->OnUpdateRuntime(dt1);
            sceneB->OnUpdateRuntime(dt2);
        }
        finalPosB = boxB.GetComponent<TransformComponent>().Translation;
        sceneB->OnRuntimeStop();
    }

    // Both simulations executed exactly 30 identical fixed steps of (1.0f / 60.0f)
    EXPECT_NEAR(finalPosA.y, finalPosB.y, 0.001f);
    EXPECT_NEAR(finalPosA.x, finalPosB.x, 0.0001f);
    EXPECT_NEAR(finalPosA.z, finalPosB.z, 0.0001f);

    // 3. Direct PhysicsWorld3D sub-step accumulator & spiral-of-death test
    {
        auto directScene = std::make_shared<Scene>();
        Entity box = directScene->CreateEntity("BoxDirect");
        auto& tc = box.GetComponent<TransformComponent>();
        tc.Translation = glm::vec3(0.0f, 10.0f, 0.0f);

        auto& rb = box.AddComponent<RigidbodyComponent>();
        rb.Type = RigidbodyComponent::BodyType::Dynamic;
        rb.Mass = 5.0f;

        auto& bc = box.AddComponent<BoxColliderComponent>();
        bc.Size = glm::vec3(1.0f, 1.0f, 1.0f);

        PhysicsWorld3D world(directScene.get());
        world.OnRuntimeStart();
        EXPECT_EQ(world.GetAccumulator(), 0.0f);

        // Small dt (5ms < 16.67ms) -> accumulator builds, no step taken, position unchanged
        world.OnUpdateRuntime(0.005f);
        EXPECT_NEAR(world.GetAccumulator(), 0.005f, 0.0001f);
        EXPECT_FLOAT_EQ(box.GetComponent<TransformComponent>().Translation.y, 10.0f);

        // Next 12ms (5ms + 12ms = 17ms >= 16.67ms) -> exactly 1 step executed
        world.OnUpdateRuntime(0.012f);
        EXPECT_NEAR(world.GetAccumulator(), 0.017f - fixedDt, 0.0005f);
        EXPECT_LT(box.GetComponent<TransformComponent>().Translation.y, 10.0f); // Position moved!

        // Frame drop spike: 1.0 second delta time. Max 4 steps allowed, accumulator flushed to 0 to prevent spiral of death
        world.OnUpdateRuntime(1.0f);
        EXPECT_EQ(world.GetAccumulator(), 0.0f);

        world.OnRuntimeStop();
        EXPECT_EQ(world.GetAccumulator(), 0.0f);
    }

    PhysicsWorld::Shutdown();
}


TEST(PhysicsWorld3DTests, ContinuousCollisionDetectionTogglingAndTunnelingPrevention) {
    using namespace Engivix;
    PhysicsWorld::Init();
    PhysicsWorld3D::Init();

    constexpr float fixedDt = 1.0f / 60.0f;

    // 1. Verify CCD toggle and runtime motion quality switching
    {
        auto scene = std::make_shared<Scene>();
        Entity eDiscrete = scene->CreateEntity("DiscreteEntity");
        auto& rbDisc = eDiscrete.AddComponent<RigidbodyComponent>();
        rbDisc.Type = RigidbodyComponent::BodyType::Dynamic;
        rbDisc.UseCCD = false;
        auto& bcDisc = eDiscrete.AddComponent<BoxColliderComponent>();
        bcDisc.Size = glm::vec3(1.0f, 1.0f, 1.0f);

        Entity eCCD = scene->CreateEntity("CCDEntity");
        auto& rbCCD = eCCD.AddComponent<RigidbodyComponent>();
        rbCCD.Type = RigidbodyComponent::BodyType::Dynamic;
        rbCCD.UseCCD = true;
        auto& bcCCD = eCCD.AddComponent<BoxColliderComponent>();
        bcCCD.Size = glm::vec3(1.0f, 1.0f, 1.0f);

        PhysicsWorld3D world(scene.get());
        world.OnRuntimeStart();

        EXPECT_FALSE(world.IsUsingCCD((uint32_t)eDiscrete.GetHandle()));
        EXPECT_TRUE(world.IsUsingCCD((uint32_t)eCCD.GetHandle()));

        // Toggle at runtime
        world.SetUseCCD((uint32_t)eDiscrete.GetHandle(), true);
        EXPECT_TRUE(world.IsUsingCCD((uint32_t)eDiscrete.GetHandle()));

        world.SetUseCCD((uint32_t)eCCD.GetHandle(), false);
        EXPECT_FALSE(world.IsUsingCCD((uint32_t)eCCD.GetHandle()));

        world.OnRuntimeStop();
    }

    // 2. High-speed projectile tunneling prevention test
    // Thin static wall at X = 0.0f (thickness 0.1m, so extent is [-0.05, +0.05])
    // Projectile box of size 0.2m (extent [-0.1, +0.1]) starting at X = -3.0m
    // Velocity = +300.0 m/s in X. In 1 fixed step (1/60s = 0.01667s), it travels 5.0m!
    // Without CCD: travels from -3.0m to +2.0m, tunneling completely past the wall.
    // With CCD: linear cast catches the wall at X ~ -0.15m, stopping it from tunneling through!
    
    // 2A. Tunneling with Discrete Motion Quality (UseCCD = false)
    float finalXDiscrete = 0.0f;
    {
        auto sceneDiscrete = std::make_shared<Scene>();

        // Static Wall at X = 0
        Entity wall = sceneDiscrete->CreateEntity("ThinWall");
        auto& wallTc = wall.GetComponent<TransformComponent>();
        wallTc.Translation = glm::vec3(0.0f, 0.0f, 0.0f);
        auto& wallBc = wall.AddComponent<BoxColliderComponent>();
        wallBc.Size = glm::vec3(0.1f, 10.0f, 10.0f);

        // Fast projectile
        Entity bullet = sceneDiscrete->CreateEntity("Bullet");
        auto& bulletTc = bullet.GetComponent<TransformComponent>();
        bulletTc.Translation = glm::vec3(-3.0f, 0.0f, 0.0f);
        auto& bulletRb = bullet.AddComponent<RigidbodyComponent>();
        bulletRb.Type = RigidbodyComponent::BodyType::Dynamic;
        bulletRb.Mass = 1.0f;
        bulletRb.UseCCD = false; // Discrete!
        auto& bulletBc = bullet.AddComponent<BoxColliderComponent>();
        bulletBc.Size = glm::vec3(0.2f, 0.2f, 0.2f);

        PhysicsWorld3D world(sceneDiscrete.get());
        world.OnRuntimeStart();

        world.SetLinearVelocity((uint32_t)bullet.GetHandle(), glm::vec3(300.0f, 0.0f, 0.0f));

        // Step physics 1 time
        world.OnUpdateRuntime(fixedDt);

        finalXDiscrete = bullet.GetComponent<TransformComponent>().Translation.x;
        world.OnRuntimeStop();
    }

    // 2B. Tunneling PREVENTED with LinearCast Motion Quality (UseCCD = true)
    float finalXCCD = 0.0f;
    {
        auto sceneCCD = std::make_shared<Scene>();

        // Static Wall at X = 0
        Entity wall = sceneCCD->CreateEntity("ThinWall");
        auto& wallTc = wall.GetComponent<TransformComponent>();
        wallTc.Translation = glm::vec3(0.0f, 0.0f, 0.0f);
        auto& wallBc = wall.AddComponent<BoxColliderComponent>();
        wallBc.Size = glm::vec3(0.1f, 10.0f, 10.0f);

        // Fast projectile with CCD
        Entity bullet = sceneCCD->CreateEntity("BulletCCD");
        auto& bulletTc = bullet.GetComponent<TransformComponent>();
        bulletTc.Translation = glm::vec3(-3.0f, 0.0f, 0.0f);
        auto& bulletRb = bullet.AddComponent<RigidbodyComponent>();
        bulletRb.Type = RigidbodyComponent::BodyType::Dynamic;
        bulletRb.Mass = 1.0f;
        bulletRb.UseCCD = true; // LinearCast!
        auto& bulletBc = bullet.AddComponent<BoxColliderComponent>();
        bulletBc.Size = glm::vec3(0.2f, 0.2f, 0.2f);

        PhysicsWorld3D world(sceneCCD.get());
        world.OnRuntimeStart();

        world.SetLinearVelocity((uint32_t)bullet.GetHandle(), glm::vec3(300.0f, 0.0f, 0.0f));

        // Step physics 1 time
        world.OnUpdateRuntime(fixedDt);

        finalXCCD = bullet.GetComponent<TransformComponent>().Translation.x;
        world.OnRuntimeStop();
    }

    // Discrete tunneled straight through the wall to X > 0.0f
    EXPECT_GT(finalXDiscrete, 0.5f);

    // CCD hit the wall and was stopped on the incoming side (X <= 0.05f)
    EXPECT_LE(finalXCCD, 0.05f);

    PhysicsWorld::Shutdown();
}

TEST(IGUISerializerTests, BindPathAndOnClickSerializationFidelity) {
    using namespace Engivix;

    auto rootCanvas = CreateRef<IGUICanvasPanel>();
    rootCanvas->SetName("MainCanvas");

    // 1. Text with BindPath
    auto textWidget = CreateRef<IGUIText>("Score: 0");
    textWidget->SetName("ScoreText");
    textWidget->SetFontSize(24.0f);
    textWidget->SetBindPath("Player.Score");
    textWidget->SetColor({ 0.9f, 0.8f, 0.2f, 1.0f });
    rootCanvas->AddChild(textWidget);

    // 2. Button with OnClickFuncName
    auto buttonWidget = CreateRef<IGUIButton>("Start Game");
    buttonWidget->SetName("StartButton");
    buttonWidget->SetOnClickFuncName("OnStartGameClicked");
    rootCanvas->AddChild(buttonWidget);

    // 3. ProgressBar with BindPath
    auto progressWidget = CreateRef<IGUIProgressBar>(0.75f);
    progressWidget->SetName("HealthBar");
    progressWidget->SetBindPath("Player.HealthPercent");
    progressWidget->SetColor({ 0.1f, 0.9f, 0.1f, 1.0f });
    rootCanvas->AddChild(progressWidget);

    // Serialize
    std::string serializedJson = IGUISerializer::Serialize(rootCanvas);
    EXPECT_FALSE(serializedJson.empty());

    // Verify raw JSON contents
    nlohmann::json parsed = nlohmann::json::parse(serializedJson);
    ASSERT_TRUE(parsed.contains("Children"));
    ASSERT_EQ(parsed["Children"].size(), 3u);

    // Check Text child JSON
    EXPECT_EQ(parsed["Children"][0]["Type"], "Text");
    EXPECT_TRUE(parsed["Children"][0].contains("BindPath"));
    EXPECT_EQ(parsed["Children"][0]["BindPath"], "Player.Score");

    // Check Button child JSON
    EXPECT_EQ(parsed["Children"][1]["Type"], "Button");
    EXPECT_TRUE(parsed["Children"][1].contains("OnClickFuncName"));
    EXPECT_EQ(parsed["Children"][1]["OnClickFuncName"], "OnStartGameClicked");

    // Check ProgressBar child JSON
    EXPECT_EQ(parsed["Children"][2]["Type"], "ProgressBar");
    EXPECT_TRUE(parsed["Children"][2].contains("BindPath"));
    EXPECT_EQ(parsed["Children"][2]["BindPath"], "Player.HealthPercent");

    // Deserialize
    Ref<IGUIWidget> deserializedRoot = IGUISerializer::Deserialize(serializedJson);
    ASSERT_NE(deserializedRoot, nullptr);
    EXPECT_EQ(deserializedRoot->GetName(), "MainCanvas");
    ASSERT_EQ(deserializedRoot->GetChildren().size(), 3u);

    // Verify Deserialized Text Widget
    auto dText = dynamic_pointer_cast<IGUIText>(deserializedRoot->GetChildren()[0]);
    ASSERT_NE(dText, nullptr);
    EXPECT_EQ(dText->GetText(), "Score: 0");
    EXPECT_EQ(dText->GetFontSize(), 24.0f);
    EXPECT_EQ(dText->GetBindPath(), "Player.Score");

    // Verify Deserialized Button Widget
    auto dButton = dynamic_pointer_cast<IGUIButton>(deserializedRoot->GetChildren()[1]);
    ASSERT_NE(dButton, nullptr);
    EXPECT_EQ(dButton->GetLabel(), "Start Game");
    EXPECT_EQ(dButton->GetOnClickFuncName(), "OnStartGameClicked");

    // Verify Deserialized ProgressBar Widget
    auto dProgress = dynamic_pointer_cast<IGUIProgressBar>(deserializedRoot->GetChildren()[2]);
    ASSERT_NE(dProgress, nullptr);
    EXPECT_FLOAT_EQ(dProgress->GetValue(), 0.75f);
    EXPECT_EQ(dProgress->GetBindPath(), "Player.HealthPercent");
}

TEST(UIEngineTests, RenderAndSafeRootWidgetResolution) {
    using namespace Engivix;

    auto scene = std::make_shared<Scene>();
    Entity uiEnt = scene->CreateEntity("UIEntity");
    auto& ui = uiEnt.AddComponent<UIComponent>();

    auto canvas = CreateRef<IGUICanvasPanel>();
    auto text = CreateRef<IGUIText>("Dynamic HUD");
    canvas->AddChild(text);
    canvas->Build();

    ui.IGUIRoot = canvas;
    ui.RootWidget = nullptr; // Explicitly null to verify no dangling void* is used

    // Verify UIEngine::Update works via IGUIRoot
    UIEngine::Update(scene, 0.016f);

    // Verify UIEngine::Render safely resolves widget via IGUIRoot without crash
    UIEngine::Render(scene, 1920, 1080);

    EXPECT_NE(ui.IGUIRoot->GetUIWidget(), nullptr);
}

TEST(VariantTests, ArbitraryStringLengthPreservationWithoutTruncation) {
    using namespace Engivix;

    std::string longPath = "assets/models/environment/dungeon_ruins/textures/materials/subsurface_scattering/dungeon_floor_tiles_4k_normal_roughness_metallic_albedo.png";
    EXPECT_GT(longPath.length(), 63ULL);

    // 1. std::string constructor
    Variant v1(longPath);
    EXPECT_EQ(v1.GetType(), Variant::Type::String);
    EXPECT_EQ(v1.StringValue, longPath);
    EXPECT_STREQ(v1.Value.AsString, longPath.c_str());
    EXPECT_EQ(ConvertVariant<std::string>(v1), longPath);
    EXPECT_STREQ(ConvertVariant<const char*>(v1), longPath.c_str());

    // 2. C-string constructor
    Variant v2(longPath.c_str());
    EXPECT_EQ(v2.GetType(), Variant::Type::String);
    EXPECT_EQ(v2.StringValue, longPath);
    EXPECT_STREQ(v2.Value.AsString, longPath.c_str());
    EXPECT_EQ(v1, v2);

    // 3. Copy constructor and assignment
    Variant v3 = v1;
    EXPECT_EQ(v3.StringValue, longPath);
    EXPECT_STREQ(v3.Value.AsString, longPath.c_str());
    EXPECT_EQ(v1, v3);

    Variant v3Assign;
    v3Assign = v1;
    EXPECT_EQ(v3Assign.StringValue, longPath);
    EXPECT_STREQ(v3Assign.Value.AsString, longPath.c_str());
    EXPECT_EQ(v1, v3Assign);

    // 4. Move constructor and assignment
    Variant v4 = std::move(v2);
    EXPECT_EQ(v4.StringValue, longPath);
    EXPECT_STREQ(v4.Value.AsString, longPath.c_str());

    Variant v4Assign;
    v4Assign = std::move(v3Assign);
    EXPECT_EQ(v4Assign.StringValue, longPath);
    EXPECT_STREQ(v4Assign.Value.AsString, longPath.c_str());

    // 5. BPVariant roundtrip
    BPVariant bpv = ToBPVariant(v1);
    EXPECT_TRUE(std::holds_alternative<std::string>(bpv));
    EXPECT_EQ(std::get<std::string>(bpv), longPath);

    Variant vRoundtrip = ToVariant(bpv);
    EXPECT_EQ(vRoundtrip.StringValue, longPath);
    EXPECT_STREQ(vRoundtrip.Value.AsString, longPath.c_str());
    EXPECT_EQ(vRoundtrip, v1);
}

TEST(EntityComponentTests, DoubleEmplaceDoesNotAssert) {
    using namespace Engivix;
    auto scene = std::make_shared<Scene>();
    Entity entity = scene->CreateEntity("OriginalTag");

    // Scene::CreateEntity already attaches IDComponent, TransformComponent, TagComponent
    EXPECT_TRUE(entity.HasComponent<IDComponent>());
    EXPECT_TRUE(entity.HasComponent<TransformComponent>());
    EXPECT_TRUE(entity.HasComponent<TagComponent>());
    EXPECT_EQ(entity.GetComponent<TagComponent>().Tag, "OriginalTag");

    // Calling AddComponent again on existing components must not crash/assert (uses emplace_or_replace)
    entity.AddComponent<TagComponent>("UpdatedTag");
    TransformComponent newTransform;
    newTransform.Translation = glm::vec3(10.0f, 20.0f, 30.0f);
    entity.AddComponent<TransformComponent>(newTransform);

    EXPECT_EQ(entity.GetComponent<TagComponent>().Tag, "UpdatedTag");
    EXPECT_FLOAT_EQ(entity.GetComponent<TransformComponent>().Translation.x, 10.0f);
    EXPECT_FLOAT_EQ(entity.GetComponent<TransformComponent>().Translation.y, 20.0f);
    EXPECT_FLOAT_EQ(entity.GetComponent<TransformComponent>().Translation.z, 30.0f);

    // Test AddOrReplaceComponent alias
    entity.AddOrReplaceComponent<TagComponent>("FinalTag");
    EXPECT_EQ(entity.GetComponent<TagComponent>().Tag, "FinalTag");
}

