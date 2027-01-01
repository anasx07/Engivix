"use client";

import { useState } from "react";
import { 
  Terminal, 
  Cpu, 
  Tv, 
  Network, 
  BrainCircuit, 
  Scroll, 
  FileCode, 
  Sparkles, 
  Layers, 
  CheckCircle2, 
  Flame, 
  ArrowRight, 
  BookOpen, 
  Code,
  Check,
  Copy,
  Volume2,
  Users,
  Wand2
} from "lucide-react";

export default function Home() {
  const [activeSection, setActiveSection] = useState("overview");
  const [copiedText, setCopiedText] = useState("");

  const copyToClipboard = (text: string, id: string) => {
    navigator.clipboard.writeText(text);
    setCopiedText(id);
    setTimeout(() => setCopiedText(""), 2000);
  };

  const sections = [
    {
      id: "overview",
      title: "Engine Overview",
      icon: <Terminal className="w-5 h-5" />,
      description: "Welcome to Engivix — a high-performance, AAA-ready native C++ game engine designed for ultimate rendering fidelity, structural type safety, and seamless runtime modularity.",
      content: (
        <div className="space-y-6">
          <div className="grid grid-cols-1 md:grid-cols-2 gap-4">
            <div className="bg-zinc-900/50 border border-zinc-800 p-5 rounded-xl">
              <h3 className="text-white font-semibold mb-2 flex items-center gap-2">
                <Sparkles className="w-4 h-4 text-emerald-400" /> Architecture Goals
              </h3>
              <p className="text-zinc-400 text-sm leading-relaxed">
                Combining the highly parallel scheduling model of Bevy, the robust structural delegation of Unreal's GAS, and the visual runtime node-path wiring of Godot into a unified, lightning-fast C++20 core.
              </p>
            </div>
            <div className="bg-zinc-900/50 border border-zinc-800 p-5 rounded-xl">
              <h3 className="text-white font-semibold mb-2 flex items-center gap-2">
                <Layers className="w-4 h-4 text-sky-400" /> Pipeline Highlights
              </h3>
              <p className="text-zinc-400 text-sm leading-relaxed">
                Natively deferred rendering with Reversed-Z depth buffering, sub-texel camera jittering, statistical variance-clamped TAA, and dynamic G-Buffer screen-space velocity map reprojection.
              </p>
            </div>
          </div>

          <div className="bg-emerald-950/20 border border-emerald-900/30 p-5 rounded-xl">
            <h4 className="text-emerald-400 font-semibold mb-2 flex items-center gap-2">
              <CheckCircle2 className="w-4 h-4" /> Production Grade Stability
            </h4>
            <p className="text-zinc-300 text-sm leading-relaxed">
              Every single engine subsystem is continuously checked and validated via a test suite of <strong>121 unit tests</strong> (with 100% test success rate), covering thread-safety, memory layouts, Lua garbage collection, and live-editing synchronization.
            </p>
          </div>

          <div className="space-y-3">
            <h3 className="text-white font-semibold text-lg">Quick Start — Standalone Download (Recommended)</h3>
            <p className="text-zinc-400 text-sm">
              Download the zero-setup Win64 package (~50 MB) and double-click <code className="text-zinc-200 font-mono">EngivixEditor.exe</code>. No Visual Studio, CMake, Ninja, Vulkan SDK, Python, or VC++ Redistributable required for Lua/Blueprint projects.
            </p>
            <div className="flex flex-wrap gap-3">
              <a
                href="https://github.com/anasx07/Engivix/releases/latest/download/Engivix-Release-Win64.zip"
                className="inline-flex items-center gap-2 bg-emerald-600 hover:bg-emerald-500 text-white font-semibold text-sm px-4 py-2 rounded-lg transition-colors"
              >
                Download v1.2.0 (Win64 ~50 MB)
              </a>
              <a
                href="https://github.com/anasx07/Engivix/releases/tag/v1.2.0"
                target="_blank"
                rel="noopener noreferrer"
                className="inline-flex items-center gap-2 bg-zinc-900 hover:bg-zinc-800 border border-zinc-700 text-zinc-200 font-medium text-sm px-4 py-2 rounded-lg transition-colors"
              >
                Release Notes
              </a>
            </div>
          </div>

          <div className="space-y-3">
            <h3 className="text-white font-semibold text-lg">Build from Source (100% Offline)</h3>
            <p className="text-zinc-400 text-sm">All third-party dependencies are vendored and stripped inside <code className="text-zinc-200 font-mono">ThirdParty/</code> (~88 MB) for zero-internet offline builds:</p>
            <div className="bg-black border border-zinc-800 p-4 rounded-lg relative font-mono text-sm text-zinc-300">
              <pre>{`git clone https://github.com/anasx07/Engivix.git
cd Engivix
Build_Ninja_Release_Editor.bat`}</pre>
              <button 
                onClick={() => copyToClipboard(`git clone https://github.com/anasx07/Engivix.git\ncd Engivix\nBuild_Ninja_Release_Editor.bat`, "clone")}
                className="absolute top-3 right-3 text-zinc-500 hover:text-white transition-colors"
              >
                {copiedText === "clone" ? <Check className="w-4 h-4 text-emerald-400" /> : <Copy className="w-4 h-4" />}
              </button>
            </div>
          </div>
        </div>
      )
    },
    {
      id: "bevy-ecs",
      title: "Bevy-Style ECS",
      icon: <Cpu className="w-5 h-5" />,
      description: "A highly-optimized native C++ Entity Component System designed after Bevy, utilizing compile-time query evaluation, custom parallel systems, and type-safe exclusions or alternatives.",
      content: (
        <div className="space-y-6">
          <div className="space-y-3">
            <h3 className="text-white font-semibold">Declaring Systems with Exclusions & Alternatives</h3>
            <p className="text-zinc-400 text-sm">
              Engivix supports native query exclusions (<code className="text-zinc-300 font-mono bg-zinc-800 px-1 rounded">Exclude&lt;T&gt;</code>) and alternatives (<code className="text-zinc-300 font-mono bg-zinc-800 px-1 rounded">Or&lt;T, U&gt;</code>) fully integrated into EnTT. Below is an example system checking physical translations while filtering out static colliders:
            </p>
            <div className="bg-black border border-zinc-800 p-4 rounded-lg relative font-mono text-sm text-zinc-300">
              <pre className="overflow-x-auto">{`// System 1: Query all actors with Transform, but EXCLUDE any with rigidbodies!
scene->AddSystem([](Query<TransformComponent, TagComponent, Exclude<RigidbodyComponent>> query) {
    for (auto [ent, transform, tag] : query.each()) {
        // Highly optimized, cached, sparse-set iteration
        transform.Translation += glm::vec3(0.0f, -9.81f, 0.0f) * 0.016f;
    }
});

// System 2: Query all actors with Transform, and EITHER TagComponent OR CameraComponent!
scene->AddSystem([](Query<TransformComponent, Or<TagComponent, CameraComponent>> query) {
    for (auto [ent, transform] : query.each()) {
        // Rejects non-matching components natively
    }
});`}</pre>
              <button 
                onClick={() => copyToClipboard(`scene->AddSystem([](Query<TransformComponent, TagComponent, Exclude<RigidbodyComponent>> query) {\n    for (auto [ent, transform, tag] : query.each()) {\n        transform.Translation += glm::vec3(0.0f, -9.81f, 0.0f) * 0.016f;\n    }\n});`, "ecs")}
                className="absolute top-3 right-3 text-zinc-500 hover:text-white transition-colors"
              >
                {copiedText === "ecs" ? <Check className="w-4 h-4 text-emerald-400" /> : <Copy className="w-4 h-4" />}
              </button>
            </div>
          </div>

          <div className="bg-zinc-900/50 border border-zinc-800 p-5 rounded-xl space-y-3">
            <h4 className="text-white font-semibold flex items-center gap-2">
              <Flame className="w-4 h-4 text-orange-400" /> Change Tracking Features
            </h4>
            <ul className="list-disc list-inside text-zinc-400 text-sm space-y-2">
              <li><code className="text-zinc-300 font-mono">Added&lt;Component&gt;</code>: Fires queries only during the initial frame a component is dynamically attached.</li>
              <li><code className="text-zinc-300 font-mono">Changed&lt;Component&gt;</code>: Executes query evaluation only if the component's internal fields were modified during the frame.</li>
              <li>Perfect, deterministic execution priority backed by a custom parallel graph scheduler.</li>
            </ul>
          </div>
        </div>
      )
    },
    {
      id: "signals",
      title: "Visual Signal Connection",
      icon: <Network className="w-5 h-5" />,
      description: "Allowing designers to visually route and wire reflected script delegates (signals) to target script methods (slots) in real-time, matching Godot's powerful signal design patterns.",
      content: (
        <div className="space-y-6">
          <div className="space-y-3">
            <h3 className="text-white font-semibold">Reflecting Delegates & Slots in C++</h3>
            <p className="text-zinc-400 text-sm">
              Use the <code className="text-zinc-300 font-mono">ReflectSignal()</code> and <code className="text-zinc-300 font-mono">ReflectSlot()</code> macros to register method signatures directly into the scripting reflection table.
            </p>
            <div className="bg-black border border-zinc-800 p-4 rounded-lg relative font-mono text-sm text-zinc-300">
              <pre className="overflow-x-auto">{`class PlayerCharacter : public ScriptableEntity {
public:
    // Declare signal reflected into the Editor UI
    ReflectSignal(OnHealthChanged, float newHealth);

    // Declare slot (target receiver)
    ReflectSlot(HealCharacter, float amount) {
        m_Health = std::min(m_Health + amount, 100.0f);
        OnHealthChanged(m_Health); // Automatically fires connected target slots!
    }
};`}</pre>
              <button 
                onClick={() => copyToClipboard(`ReflectSignal(OnHealthChanged, float newHealth);\nReflectSlot(HealCharacter, float amount) { ... }`, "signals")}
                className="absolute top-3 right-3 text-zinc-500 hover:text-white transition-colors"
              >
                {copiedText === "signals" ? <Check className="w-4 h-4 text-emerald-400" /> : <Copy className="w-4 h-4" />}
              </button>
            </div>
          </div>

          <div className="bg-zinc-900/50 border border-zinc-800 p-5 rounded-xl space-y-3">
            <h4 className="text-white font-semibold">Editor Tab Integration</h4>
            <p className="text-zinc-400 text-sm leading-relaxed">
              Inside the <strong>Details Panel</strong>, a dedicated <strong>Signals</strong> tab lets designers select a target entity in the scene, filter through all available reflected methods, and connect delegates visually without writing a single line of code. All signal connections are serialized into the standard <code className="text-zinc-300 font-mono">SignalConnectionComponent</code> for robust playback.
            </p>
          </div>
        </div>
      )
    },
    {
      id: "graphics",
      title: "AAA Motion Vectors & TAA",
      icon: <Tv className="w-5 h-5" />,
      description: "A complete high-end deferred rendering pipeline supporting sub-texel jittering, Reversed-Z depth buffers, statistical AABB variance clamping, and full G-Buffer screen-space motion vectors.",
      content: (
        <div className="space-y-6">
          <div className="grid grid-cols-1 md:grid-cols-2 gap-4">
            <div className="bg-zinc-900/50 border border-zinc-800 p-5 rounded-xl">
              <h3 className="text-white font-semibold mb-2">G-Buffer Attachment 4 (GBufferD)</h3>
              <p className="text-zinc-400 text-sm leading-relaxed">
                Natively outputs high-fidelity <strong>RG16F</strong> motion vectors per fragment. These vectors combine camera translation, camera rotation, and individual dynamic mesh transforms into a single coordinate delta.
              </p>
            </div>
            <div className="bg-zinc-900/50 border border-zinc-800 p-5 rounded-xl">
              <h3 className="text-white font-semibold mb-2">Reversed-Z Depth Bounds</h3>
              <p className="text-zinc-400 text-sm leading-relaxed">
                By maintaining depth ranges in Reverse-Z (<code className="text-zinc-300 font-mono">0.0f</code> at far planes, <code className="text-zinc-300 font-mono">1.0f</code> at near planes), background trailing and ghosting artifacts are rejected instantly.
              </p>
            </div>
          </div>

          <div className="space-y-3">
            <h3 className="text-white font-semibold">Motion Vector Output in Geometry Pass</h3>
            <p className="text-zinc-400 text-sm">
              Our deferred geometry shader calculates the screen-space offset between current and previous frame clip-space coordinates on every fragment:
            </p>
            <div className="bg-black border border-zinc-800 p-4 rounded-lg relative font-mono text-sm text-zinc-300">
              <pre className="overflow-x-auto">{`// DeferredGeometry.exsh (Vertex Shader Section)
void main() {
    v_WorldPos = float3(mul(a_InstanceTransform, float4(a_Position, 1.0)));
    float3 prevWorldPos = float3(mul(a_InstancePrevTransform, float4(a_Position, 1.0)));

    gl_Position = mul(u_ViewProjection, float4(v_WorldPos, 1.0));
    v_CurrentClipPos = gl_Position;
    v_PrevClipPos = mul(u_PrevViewProjection, float4(prevWorldPos, 1.0));
}

// DeferredGeometry.exsh (Fragment Shader Section)
void main() {
    // ... write normal albedo, positions ...
    float2 currentNDC = v_CurrentClipPos.xy / v_CurrentClipPos.w;
    float2 prevNDC = v_PrevClipPos.xy / v_PrevClipPos.w;

    float2 currentUV = currentNDC * 0.5 + 0.5;
    float2 prevUV = prevNDC * 0.5 + 0.5;

    GBufferD = currentUV - prevUV; // Screen-Space velocity written directly!
}`}</pre>
              <button 
                onClick={() => copyToClipboard(`float2 currentNDC = v_CurrentClipPos.xy / v_CurrentClipPos.w;\nfloat2 prevNDC = v_PrevClipPos.xy / v_PrevClipPos.w;\nGBufferD = currentUV - prevUV;`, "mv")}
                className="absolute top-3 right-3 text-zinc-500 hover:text-white transition-colors"
              >
                {copiedText === "mv" ? <Check className="w-4 h-4 text-emerald-400" /> : <Copy className="w-4 h-4" />}
              </button>
            </div>
          </div>

          <div className="bg-black border border-zinc-800 p-4 rounded-lg space-y-3">
            <h4 className="text-white font-semibold">TAA History Reprojection with G-Buffer Velocity</h4>
            <p className="text-zinc-400 text-sm">
              Instead of performing heavy, precision-limited world-space depth reconstruction on the TAA pass, we sample the pre-calculated velocity vector directly to find our history UV coordinates:
            </p>
            <pre className="text-zinc-300 font-mono text-sm bg-zinc-950 p-3 rounded border border-zinc-900">{`// TAA.exsh (History Lookup)
float2 velocity = texture(u_VelocityMap, v_TexCoord).xy;
float2 prevTexCoord = v_TexCoord - velocity; // Mathematically perfect reprojection!

float3 historyColor = texture(u_HistoryColor, prevTexCoord).rgb;`}</pre>
          </div>
        </div>
      )
    },
    {
      id: "behavior-trees",
      title: "Unreal-Style GAS & BT Guide",
      icon: <BrainCircuit className="w-5 h-5" />,
      description: "A comprehensive guide on what Behavior Trees are, when to use them, and how to visually configure, serialize, and live-debug them inside Engivix.",
      content: (
        <div className="space-y-6">
          {/* Section 1 */}
          <div className="bg-zinc-900/50 border border-zinc-800 p-6 rounded-xl space-y-3">
            <h3 className="text-white font-bold text-lg flex items-center gap-2">
              <Sparkles className="w-5 h-5 text-emerald-400" /> What is a Behavior Tree (BT)?
            </h3>
            <p className="text-zinc-300 text-sm leading-relaxed">
              A <strong>Behavior Tree (BT)</strong> is a powerful mathematical model of execution used to construct modular and highly reactive AI systems. Unlike old-fashioned Finite State Machines (FSMs) which quickly devolve into messy, unmaintainable spaghetti code as states increase, Behavior Trees are structured hierarchically:
            </p>
            <ul className="list-disc list-inside text-zinc-400 text-xs space-y-1.5 pl-2">
              <li><strong>Composites (Control Flow):</strong> <code className="text-zinc-300 font-mono bg-zinc-800 px-1 rounded">Sequences</code> (execute children left-to-right until one fails) and <code className="text-zinc-300 font-mono bg-zinc-800 px-1 rounded">Selectors</code> (execute children left-to-right until one succeeds).</li>
              <li><strong>Decorators (Conditionals):</strong> Wrappers like <code className="text-zinc-300 font-mono bg-zinc-800 px-1 rounded">Cooldown</code> that dictate if a subtree is allowed to run.</li>
              <li><strong>Leaf Tasks (Actions):</strong> Direct execution tasks like <code className="text-zinc-300 font-mono bg-zinc-800 px-1 rounded">Wait</code> or <code className="text-zinc-300 font-mono bg-zinc-800 px-1 rounded">SetBlackboard</code>.</li>
              <li><strong>Blackboard (Memory):</strong> A localized variant-map dictionary storing short-term memory keys (e.g. <code className="text-zinc-300 font-mono">"HasTarget" = true</code>) shared between C++ systems and the BT.</li>
            </ul>
          </div>

          {/* Section 2 */}
          <div className="grid grid-cols-1 md:grid-cols-2 gap-4">
            <div className="bg-zinc-900/50 border border-zinc-800 p-5 rounded-xl space-y-2">
              <h3 className="text-white font-bold text-sm">When to Use Behavior Trees?</h3>
              <p className="text-zinc-400 text-xs leading-relaxed">
                Use BTs whenever your NPCs need to perform multiple nested decisions. For example, a Guard NPC patrolling waypoints, but reacting instantly to chase the player if spotted, and running away to search for a health pack when HP drops below 30%. BTs keep these systems completely modular and drag-and-drop.
              </p>
            </div>
            <div className="bg-zinc-900/50 border border-zinc-800 p-5 rounded-xl space-y-2">
              <h3 className="text-white font-bold text-sm">How and Where to Use inside Engivix?</h3>
              <p className="text-zinc-400 text-xs leading-relaxed">
                Create an <code className="text-zinc-300 font-mono">.exbt</code> asset inside your content drawer, double-click to open our custom <strong>Behavior Tree Editor</strong>, and visually wire composites to your subtrees. Once saved, equip your entity with <code className="text-zinc-300 font-mono">BehaviorTreeComponent</code> and load it during play!
              </p>
            </div>
          </div>

          {/* Section 3 */}
          <div className="bg-emerald-950/20 border border-emerald-900/30 p-5 rounded-xl space-y-2">
            <h4 className="text-emerald-400 font-semibold flex items-center gap-2">
              <CheckCircle2 className="w-4 h-4" /> Live PIE Debugging Glows
            </h4>
            <p className="text-zinc-300 text-xs leading-relaxed">
              When running the game in PIE, select any active Guard NPC. The BT editor will automatically receive high-precision frame-based telemetry, flashing the running nodes in <strong>Glowing Gold/Yellow</strong>, successfully executed branches in <strong>Glowing Neon Green</strong>, and failed conditions in <strong>Glowing Red</strong>.
            </p>
          </div>

          <div className="space-y-3">
            <h3 className="text-white font-semibold">Gameplay Ability execution flow (GAS)</h3>
            <p className="text-zinc-400 text-sm">
              Abilities inherit from a base `GameplayAbility` class featuring built-in cost, cooldown, and blocked tags checks:
            </p>
            <div className="bg-black border border-zinc-800 p-4 rounded-lg relative font-mono text-sm text-zinc-300">
              <pre className="overflow-x-auto">{`class FireballAbility : public GameplayAbility {
public:
    FireballAbility() {
        AbilityTags.push_back("Ability.Fireball");
        BlockAbilitiesWithTag.push_back("State.Poisoned"); // Can't cast if poisoned!

        // Cost: 20 Mana
        CostEffect.Duration = -1.0f; // Instant Effect
        CostEffect.Modifiers.push_back({ AttributeType::Mana, AttributeModifier::ModifierType::FlatAdd, -20.0f });

        // Cooldown: 1.0s duration, grants tag "Cooldown.Fireball"
        CooldownEffect.Duration = 1.0f;
        CooldownEffect.GrantedTags.push_back("Cooldown.Fireball");
    }

    virtual void OnActivate(Entity actor) override {
        // Cast fireball projectile!
    }
};`}</pre>
              <button 
                onClick={() => copyToClipboard(`class FireballAbility : public GameplayAbility { ... }`, "gas")}
                className="absolute top-3 right-3 text-zinc-500 hover:text-white transition-colors"
              >
                {copiedText === "gas" ? <Check className="w-4 h-4 text-emerald-400" /> : <Copy className="w-4 h-4" />}
              </button>
            </div>
          </div>
        </div>
      )
    },
    {
      id: "scripting",
      title: "Lua & Blueprints Integration",
      icon: <Scroll className="w-5 h-5" />,
      description: "Propagating compile-time Bevy-style ECS queries natively into dynamic Lua scripts and visual Blueprint VM execution graphs.",
      content: (
        <div className="space-y-6">
          <div className="space-y-3">
            <h3 className="text-white font-semibold">Lua Scripting ECS Query Bindings</h3>
            <p className="text-zinc-400 text-sm">
              Our lightweight Lua backend exposes a global <code className="text-zinc-300 font-mono">ECS.Query</code> library to let designers perform highly-optimized, dynamic sparse-set queries on the fly:
            </p>
            <div className="bg-black border border-zinc-800 p-4 rounded-lg relative font-mono text-sm text-zinc-300">
              <pre className="overflow-x-auto">{`-- Lua Script update loop
function OnUpdate(deltaTime)
    -- Query all entities with Transform and MeshRenderer, 
    -- but EXCLUDE any with a CameraComponent or SkySphereComponent!
    local matchedEntities = ECS.Query(
        { "TransformComponent", "MeshRendererComponent" },
        { "CameraComponent", "SkySphereComponent" }
    )

    for i, entityId in ipairs(matchedEntities) do
        -- Perform dynamic runtime modifications!
    end
end`}</pre>
              <button 
                onClick={() => copyToClipboard(`local matchedEntities = ECS.Query(\n    { "TransformComponent", "MeshRendererComponent" },\n    { "CameraComponent", "SkySphereComponent" }\n)`, "lua")}
                className="absolute top-3 right-3 text-zinc-500 hover:text-white transition-colors"
              >
                {copiedText === "lua" ? <Check className="w-4 h-4 text-emerald-400" /> : <Copy className="w-4 h-4" />}
              </button>
            </div>
          </div>

          <div className="bg-zinc-900/50 border border-zinc-800 p-5 rounded-xl space-y-3">
            <h3 className="text-white font-semibold">Visual Blueprint Query Node</h3>
            <p className="text-zinc-400 text-sm leading-relaxed">
              Visual scripters can spawn the <strong>ECS Query</strong> node in any blueprint graph. The node features input fields for Includes, Excludes, and Ors component lists, and outputs a compiled execution path (<code className="text-zinc-300 font-mono">Then</code>) alongside an array of matched actor IDs (<code className="text-zinc-300 font-mono">Entities</code>).
            </p>
          </div>
        </div>
      )
    },
    {
      id: "tut-player",
      title: "Tutorial: Lua Player Controller",
      icon: <BookOpen className="w-5 h-5 text-emerald-400" />,
      description: "Step-by-step tutorial on building a fully responsive, keyboard and gamepad-driven Player Controller script in Lua, integrated with CharacterControllerComponent.",
      content: (
        <div className="space-y-6">
          <div className="space-y-3 text-zinc-300 text-sm leading-relaxed">
            <p>This ready-to-use Lua script manages axis inputs, translates movement vector based on camera direction, handles jumping, and hooks into dynamic physics collision triggers.</p>
            <h4 className="text-white font-semibold mt-4">1. Create script file <code className="text-zinc-300 font-mono bg-zinc-800 px-1 rounded">PlayerController.lua</code></h4>
            <div className="bg-black border border-zinc-800 p-4 rounded-lg relative font-mono text-sm text-zinc-300">
              <pre className="overflow-x-auto">{`-- PlayerController.lua
-- Executed on entities equipped with CharacterControllerComponent and NativeScriptComponent

local moveSpeed = 8.0
local jumpForce = 12.0

function OnCreate()
    Log("PlayerController: OnCreate called on entity " .. Entity.id)
    
    -- Register Action Mappings
    Input.AddActionMapping("Jump", KeyCode.Space)
    Input.AddGamepadActionMapping("Jump", GamepadButton.A)

    -- Register Axis Mappings for Movement
    Input.AddAxisMapping("MoveForward", KeyCode.W, 1.0)
    Input.AddAxisMapping("MoveForward", KeyCode.S, -1.0)
    Input.AddGamepadAxisMapping("MoveForward", GamepadAxis.LeftY, -1.0)

    Input.AddAxisMapping("MoveRight", KeyCode.D, 1.0)
    Input.AddAxisMapping("MoveRight", KeyCode.A, -1.0)
    Input.AddGamepadAxisMapping("MoveRight", GamepadAxis.LeftX, 1.0)
end

function OnUpdate(deltaTime)
    -- Evaluate current movement inputs
    local forward = Input.GetAxisValue("MoveForward")
    local right = Input.GetAxisValue("MoveRight")

    -- Combine into vector
    local movement = { x = right * moveSpeed, y = 0.0, z = forward * moveSpeed }

    -- Apply translation directly to CharacterControllerComponent
    SetVelocity(movement.x, movement.y, movement.z)

    -- Handle Jump Action
    if Input.IsActionPressed("Jump") then
        Jump(jumpForce)
    end
end

-- Hook into physics trigger overlap start
function OnCollisionBegin(otherEntityId)
    Log("PlayerController: Overlapped with entity ID " .. otherEntityId)
end`}</pre>
              <button 
                onClick={() => copyToClipboard(`-- PlayerController.lua\nlocal moveSpeed = 8.0\nlocal jumpForce = 12.0\n\nfunction OnCreate()...`, "tut-player-lua")}
                className="absolute top-3 right-3 text-zinc-500 hover:text-white transition-colors"
              >
                {copiedText === "tut-player-lua" ? <Check className="w-4 h-4 text-emerald-400" /> : <Copy className="w-4 h-4" />}
              </button>
            </div>
          </div>
        </div>
      )
    },
    {
      id: "tut-gas",
      title: "Tutorial: Spellcasting with GAS",
      icon: <BookOpen className="w-5 h-5 text-emerald-400" />,
      description: "Step-by-step tutorial on granting, validating, and casting spells utilizing C++ Gameplay Abilities (GAS) with full cost and cooldown validation.",
      content: (
        <div className="space-y-6">
          <div className="space-y-3 text-zinc-300 text-sm leading-relaxed">
            <p>Learn how to declare a native <code className="text-zinc-300 font-mono bg-zinc-800 px-1 rounded">HealSpellAbility</code>, configure its cooldown/mana costs, grant the ability to an entity equipped with the Ability System, and trigger execution.</p>
            <h4 className="text-white font-semibold mt-4">C++ Implementation Example</h4>
            <div className="bg-black border border-zinc-800 p-4 rounded-lg relative font-mono text-sm text-zinc-300">
              <pre className="overflow-x-auto">{`#include "Engivix/GAS/GAS.h"

// 1. Declare custom Spell ability
class HealSpellAbility : public Engivix::GameplayAbility {
public:
    HealSpellAbility() {
        AbilityTags.push_back("Ability.HealSpell");
        BlockAbilitiesWithTag.push_back("State.Poisoned"); // Can't heal if poisoned!

        // Cost: 25 Mana
        CostEffect.Duration = -1.0f; // Instant
        CostEffect.Modifiers.push_back({ 
            Engivix::AttributeType::Mana, 
            Engivix::AttributeModifier::ModifierType::FlatAdd, 
            -25.0f 
        });

        // Cooldown: 5.0 seconds
        CooldownEffect.Duration = 5.0f;
        CooldownEffect.GrantedTags.push_back("Cooldown.HealSpell");
    }

    virtual void OnActivate(Engivix::Entity actor) override {
        if (actor.HasComponent<Engivix::AttributeSetComponent>()) {
            auto& attrs = actor.GetComponent<Engivix::AttributeSetComponent>();
            
            // Add +50 Health flat-add instantly
            float curHealth = attrs.GetCurrentValue(Engivix::AttributeType::Health);
            attrs.SetBaseValue(Engivix::AttributeType::Health, curHealth + 50.0f);
            
            Engivix::ENG_INFO("Heal Spell Activated! Health restored by 50.");
        }
    }
};

// 2. Grant and Trigger Ability inside your game setup:
void SetupCharacter(Engivix::Entity hero) {
    auto& asc = hero.GetComponent<Engivix::AbilitySystemComponent>();
    auto& attrs = hero.GetComponent<Engivix::AttributeSetComponent>();

    attrs.SetBaseValue(Engivix::AttributeType::Health, 50.0f);
    attrs.SetBaseValue(Engivix::AttributeType::Mana, 100.0f);

    // Grant Heal Ability to hero
    asc.GrantAbility(std::make_shared<HealSpellAbility>());

    // Trigger Activation (succeeds!)
    bool success = asc.ActivateAbilityByTag(hero, "Ability.HealSpell");
    // hero Mana reduces to 75.0f, Health increases to 100.0f, on cooldown for 5s!
}`}</pre>
              <button 
                onClick={() => copyToClipboard(`class HealSpellAbility : public Engivix::GameplayAbility { ... }`, "tut-gas-cpp")}
                className="absolute top-3 right-3 text-zinc-500 hover:text-white transition-colors"
              >
                {copiedText === "tut-gas-cpp" ? <Check className="w-4 h-4 text-emerald-400" /> : <Copy className="w-4 h-4" />}
              </button>
            </div>
          </div>
        </div>
      )
    },
    {
      id: "tut-ai",
      title: "Tutorial: AI Guard Patrol with BT",
      icon: <BookOpen className="w-5 h-5 text-emerald-400" />,
      description: "Step-by-step tutorial on constructing AI Guard behaviors combining Sequence, Selector, and Wait nodes visually and serializing them into .exbt assets.",
      content: (
        <div className="space-y-6">
          <div className="space-y-3 text-zinc-300 text-sm leading-relaxed">
            <p>Construct a robust AI Guard Patrol sequence that checks if a target player is spotted, chases them, and otherwise returns to the waypoint route and waits for 2 seconds.</p>
            <h4 className="text-white font-semibold mt-4">Behavior Tree Structure Schema (.exbt)</h4>
            <div className="bg-black border border-zinc-800 p-4 rounded-lg relative font-mono text-sm text-zinc-300">
              <pre className="overflow-x-auto">{`{
    "Type": "Selector",
    "Name": "Guard Root Selector",
    "Children": [
        {
            "Type": "Sequence",
            "Name": "Chase Target Sequence",
            "Children": [
                {
                    "Type": "SetBlackboard",
                    "Name": "Is Spotted Check",
                    "Key": "HasTarget",
                    "ValueType": "Bool",
                    "Value": "true"
                },
                {
                    "Type": "Wait",
                    "Name": "Chase Delay",
                    "WaitTime": 0.5
                }
            ]
        },
        {
            "Type": "Sequence",
            "Name": "Waypoint Patrol Sequence",
            "Children": [
                {
                    "Type": "Wait",
                    "Name": "Patrol Wait",
                    "WaitTime": 2.0
                },
                {
                    "Type": "Cooldown",
                    "Name": "Patrol Cooldown",
                    "CooldownTime": 1.0,
                    "Child": {
                        "Type": "SetBlackboard",
                        "Name": "Go to Waypoint",
                        "Key": "HasWaypoint",
                        "ValueType": "Bool",
                        "Value": "true"
                    }
                }
            ]
        }
    ]
}`}</pre>
              <button 
                onClick={() => copyToClipboard(`{\n    "Type": "Selector",\n    "Name": "Guard Root Selector",...}`, "tut-bt-json")}
                className="absolute top-3 right-3 text-zinc-500 hover:text-white transition-colors"
              >
                {copiedText === "tut-bt-json" ? <Check className="w-4 h-4 text-emerald-400" /> : <Copy className="w-4 h-4" />}
              </button>
            </div>
          </div>
        </div>
      )
    },
    {
      id: "nedo-cloth",
      title: "NeDO GPU Cloth Simulation",
      icon: <Layers className="w-5 h-5" />,
      description: "Cross-GPU real-time cloth simulation powered by NVIDIA NeDO (Neural Deformable Optimizer) in NVRHI HLSL Compute Shaders, with an automatic built-in XPBD/VBD fallback.",
      content: (
        <div className="space-y-6">
          <div className="grid grid-cols-1 md:grid-cols-2 gap-4">
            <div className="bg-zinc-900/50 border border-zinc-800 p-5 rounded-xl">
              <h3 className="text-white font-semibold mb-2 flex items-center gap-2">
                <Cpu className="w-4 h-4 text-emerald-400" /> Cross-GPU NVRHI Compute
              </h3>
              <p className="text-zinc-400 text-sm leading-relaxed">
                Runs directly in HLSL Compute Shaders (<code className="text-emerald-300">NeDOClothSimulate.hlsl</code>) across D3D12, D3D11, and Vulkan with zero external ML runtime dependencies.
              </p>
            </div>
            <div className="bg-zinc-900/50 border border-zinc-800 p-5 rounded-xl">
              <h3 className="text-white font-semibold mb-2 flex items-center gap-2">
                <BrainCircuit className="w-4 h-4 text-cyan-400" /> Neural + XPBD Fallback
              </h3>
              <p className="text-zinc-400 text-sm leading-relaxed">
                Load compact <code className="text-cyan-300">.nedo</code> binary weights (~110K params) for learned GNN iterative optimization, or leave <code className="text-cyan-300">WeightsPath</code> empty to use the built-in XPBD fallback immediately.
              </p>
            </div>
          </div>

          <div className="space-y-3">
            <h3 className="text-white font-semibold text-base">1. Attach ClothComponent to an Entity (C++)</h3>
            <div className="relative bg-zinc-950 border border-zinc-800 rounded-xl p-4 font-mono text-xs text-zinc-300">
              <pre className="overflow-x-auto">{`auto entity = scene->CreateEntity("FlagCloth");
auto& cloth = entity.AddComponent<Engivix::ClothComponent>();
cloth.Enabled = true;
cloth.Gravity = { 0.0f, -9.81f, 0.0f };
cloth.Wind = { 2.0f, 0.0f, 0.5f };
cloth.Stiffness = 0.85f;
cloth.SolverIterations = 8;
cloth.Substeps = 2;
cloth.PinnedVertices = { 0, 1 };

// Optional: load exported NeDO neural weights (empty = XPBD fallback)
cloth.WeightsPath = "Content/Cloth/nedo_cloth.nedo";`}</pre>
              <button
                onClick={() => copyToClipboard(`auto entity = scene->CreateEntity("FlagCloth");\nauto& cloth = entity.AddComponent<Engivix::ClothComponent>();\ncloth.Enabled = true;\ncloth.Gravity = { 0.0f, -9.81f, 0.0f };\ncloth.Wind = { 2.0f, 0.0f, 0.5f };\ncloth.Stiffness = 0.85f;\ncloth.SolverIterations = 8;\ncloth.Substeps = 2;\ncloth.PinnedVertices = { 0, 1 };\ncloth.WeightsPath = "Content/Cloth/nedo_cloth.nedo";`, "nedo-cpp")}
                className="absolute top-3 right-3 text-zinc-500 hover:text-white transition-colors"
              >
                {copiedText === "nedo-cpp" ? <Check className="w-4 h-4 text-emerald-400" /> : <Copy className="w-4 h-4" />}
              </button>
            </div>
          </div>

          <div className="space-y-3">
            <h3 className="text-white font-semibold text-base">2. Per-Frame GPU Compute Pipeline</h3>
            <div className="bg-zinc-900/40 border border-zinc-800 rounded-xl p-4 text-sm text-zinc-300 space-y-2">
              <p><strong className="text-white">Pass 1 — CS_PredictPositions:</strong> Semi-implicit Euler integration with gravity, wind, damping, and pinned vertex constraints.</p>
              <p><strong className="text-white">Pass 2 — CS_NeDOStep / CS_SolveXPBD:</strong> Runs learned NeDO iterative optimization when <code className="text-emerald-300">.nedo</code> weights are loaded (or XPBD edge relaxation fallback), interleaved with penetration-free floor and sphere collision truncation.</p>
              <p><strong className="text-white">Pass 3 — CS_FinalizeVelocities:</strong> Recomputes vertex velocities from solved positions and exposes the GPU buffer via <code className="text-cyan-300">renderer.GetClothSolver(entityID)-&gt;GetPositionsBuffer()</code>.</p>
            </div>
          </div>

          <div className="space-y-3">
            <h3 className="text-white font-semibold text-base">3. Export Weights from NVIDIA NeDO (PyTorch → .nedo)</h3>
            <div className="relative bg-zinc-950 border border-zinc-800 rounded-xl p-4 font-mono text-xs text-zinc-300">
              <pre className="overflow-x-auto">{`# Convert a zhojyu/nedo PyTorch checkpoint (.pt / .pth) to Engivix .nedo format:
python Tools/export_nedo_weights.py --input nedo_checkpoint.pt --output Content/Cloth/nedo_cloth.nedo

# Or generate a valid demo .nedo file without PyTorch:
python Tools/export_nedo_weights.py --demo --output scratch/demo_cloth.nedo`}</pre>
              <button
                onClick={() => copyToClipboard(`python Tools/export_nedo_weights.py --input nedo_checkpoint.pt --output Content/Cloth/nedo_cloth.nedo`, "nedo-export")}
                className="absolute top-3 right-3 text-zinc-500 hover:text-white transition-colors"
              >
                {copiedText === "nedo-export" ? <Check className="w-4 h-4 text-emerald-400" /> : <Copy className="w-4 h-4" />}
              </button>
            </div>
          </div>
        </div>
      )
    },
    {
      id: "ribbon-trail",
      title: "Ribbon Trail VFX",
      icon: <Wand2 className="w-5 h-5 text-violet-400" />,
      description: "Generic arc-interpolated ribbon trail VFX (compatible with Rigmatik animforge.effect.export presets) — works for sword slashes, car taillights, football power shots, and spells with automatic HDR Bloom.",
      content: (
        <div className="space-y-6">
          <div className="bg-zinc-900/50 border border-zinc-800 p-5 rounded-xl space-y-2">
            <h3 className="text-white font-semibold flex items-center gap-2">
              <Sparkles className="w-4 h-4 text-violet-400" /> Where to Find It in the Editor
            </h3>
            <ol className="list-decimal list-inside text-zinc-300 text-sm space-y-1.5">
              <li>Select any actor (e.g. a sword attached via <code className="font-mono bg-zinc-800 px-1 rounded">SocketAttachmentComponent</code>, a car, or a projectile).</li>
              <li>In the <strong>Details Panel</strong>, click the green <strong>+ Add</strong> button → <strong>Ribbon Trail</strong>.</li>
              <li>Click one of the <strong>6 1-click Rigmatik presets</strong>: <code className="font-mono bg-zinc-800 px-1 rounded">Sword</code>, <code className="font-mono bg-zinc-800 px-1 rounded">Fire</code>, <code className="font-mono bg-zinc-800 px-1 rounded">Frost</code>, <code className="font-mono bg-zinc-800 px-1 rounded">Neon</code>, <code className="font-mono bg-zinc-800 px-1 rounded">Arcane</code>, or <code className="font-mono bg-zinc-800 px-1 rounded">Blood</code>.</li>
              <li>Toggle <strong>Emitting</strong> on/off during attack windows (or from C++/Lua). When turned off, the trail freezes and plays a burn-edge breakup fade.</li>
            </ol>
          </div>

          <div className="grid grid-cols-1 md:grid-cols-2 gap-4">
            <div className="bg-zinc-900/50 border border-zinc-800 p-5 rounded-xl space-y-2">
              <h4 className="text-white font-semibold text-sm">Import Any Rigmatik Preset (.json)</h4>
              <p className="text-zinc-400 text-xs leading-relaxed">
                Paste the path to any Rigmatik <code className="text-zinc-200 font-mono">animforge.effect.export</code> JSON file into the <strong>Rigmatik JSON</strong> field in Details. Engivix auto-loads base/mid/tip colors, layers, reach, width, noise, flow speed, erosion, rim glow, and lifetime directly into the native <code className="text-zinc-200 font-mono">RibbonTrail.hlsl</code> shader.
              </p>
            </div>
            <div className="bg-zinc-900/50 border border-zinc-800 p-5 rounded-xl space-y-2">
              <h4 className="text-white font-semibold text-sm">Expert Settings (Click &ldquo;Expert&rdquo;)</h4>
              <p className="text-zinc-400 text-xs leading-relaxed">
                Exposes <code className="text-zinc-200 font-mono">Width</code>, <code className="text-zinc-200 font-mono">Reach</code>, <code className="text-zinc-200 font-mono">Intensity</code> (drives HDR Bloom), <code className="text-zinc-200 font-mono">Flow Speed</code>, <code className="text-zinc-200 font-mono">Erosion</code>, <code className="text-zinc-200 font-mono">Rim Glow</code>, <code className="text-zinc-200 font-mono">Noise Scale</code>, and <code className="text-zinc-200 font-mono">Ground Clip Y</code>. Fast swings use 3° spherical arc interpolation so trails stay round even at low FPS.
              </p>
            </div>
          </div>

          <div className="bg-black border border-zinc-800 p-4 rounded-lg relative font-mono text-xs text-zinc-300">
            <pre className="overflow-x-auto">{`// Toggle a RibbonTrailComponent from C++ gameplay code:
auto& trail = entity.GetComponent<RibbonTrailComponent>();
trail.Preset = static_cast<int>(RibbonTrailPreset::Arcane);
trail.Emitting = isAttacking; // freezes & fades automatically on false`}</pre>
          </div>
        </div>
      )
    },
    {
      id: "audio-p5",
      title: "Vehicle Audio & Audio Cues",
      icon: <Volume2 className="w-5 h-5 text-amber-400" />,
      description: "Data-driven .excue Sound Cue containers with weighted anti-repeat randomization, plus a zero-WAV procedural Forza/FMOD-style Vehicle RPM Synthesizer.",
      content: (
        <div className="space-y-6">
          <div className="grid grid-cols-1 md:grid-cols-2 gap-4">
            <div className="bg-zinc-900/50 border border-zinc-800 p-5 rounded-xl space-y-2">
              <h3 className="text-white font-semibold text-sm">Vehicle Audio (Zero .wav Required)</h3>
              <ol className="list-decimal list-inside text-zinc-400 text-xs space-y-1.5">
                <li>Select your car entity (with <code className="text-zinc-200 font-mono">VehicleComponent</code>).</li>
                <li>Click the green <strong>+ Add</strong> button → <strong>Vehicle Audio</strong>.</li>
                <li>Pick a 1-click preset: <strong>Inline 4</strong>, <strong>V6 Sport</strong>, <strong>V8 Muscle</strong>, or <strong>Electric EV</strong>.</li>
                <li>Watch the live <strong>Freq: XX Hz</strong> readout react to <code className="text-zinc-200 font-mono">EngineRPM</code>, gear shifts (upshift exhaust pop), and redline rev-limiter stutter.</li>
                <li>Click <strong>Expert</strong> to tune <code className="text-zinc-200 font-mono">Idle RPM</code>, <code className="text-zinc-200 font-mono">Redline RPM</code>, <code className="text-zinc-200 font-mono">Exhaust Rasp</code>, and <code className="text-zinc-200 font-mono">Turbo Whine</code>.</li>
              </ol>
            </div>
            <div className="bg-zinc-900/50 border border-zinc-800 p-5 rounded-xl space-y-2">
              <h3 className="text-white font-semibold text-sm">Audio Cue Containers (.excue)</h3>
              <p className="text-zinc-400 text-xs leading-relaxed">
                Group multiple sound variants into a single <code className="text-zinc-200 font-mono">.excue</code> JSON asset with weighted random selection, <strong>AvoidLastIndex</strong> anti-repetition, volume/pitch randomization, cooldown throttling, and concurrency caps. Automatically preserved by Shipping packaging (<code className="text-zinc-200 font-mono">SmartBuildStripper</code>).
              </p>
            </div>
          </div>

          <div className="bg-black border border-zinc-800 p-4 rounded-lg relative font-mono text-xs text-zinc-300">
            <pre className="overflow-x-auto">{`-- Play .excue Sound Cue & control pitch from Lua:
local h = Audio.PlayCue("Content/Audio/FootstepStone.excue", 0.9)
Audio.PlayCueAt("Content/Audio/SwordImpact.excue", x, y, z, 1.0)
Audio.SetPitch(h, 1.08)`}</pre>
            <button
              onClick={() => copyToClipboard(`local h = Audio.PlayCue("Content/Audio/FootstepStone.excue", 0.9)\nAudio.PlayCueAt("Content/Audio/SwordImpact.excue", x, y, z, 1.0)\nAudio.SetPitch(h, 1.08)`, "audio-lua")}
              className="absolute top-3 right-3 text-zinc-500 hover:text-white transition-colors"
            >
              {copiedText === "audio-lua" ? <Check className="w-4 h-4 text-emerald-400" /> : <Copy className="w-4 h-4" />}
            </button>
          </div>
        </div>
      )
    },
    {
      id: "vat-crowds",
      title: "VAT Crowds & Smart Assets",
      icon: <Users className="w-5 h-5 text-sky-400" />,
      description: "Render 2,000–20,000 animated stadium spectators in 1 single instanced GPU draw call with accurate water reflection & refraction, plus automatic Source-vs-Cooked asset management.",
      content: (
        <div className="space-y-6">
          <div className="bg-zinc-900/50 border border-zinc-800 p-5 rounded-xl space-y-2">
            <h3 className="text-white font-semibold text-sm">How to Use Stadium Crowd (VAT)</h3>
            <ol className="list-decimal list-inside text-zinc-300 text-xs space-y-1.5">
              <li>Open <strong>Place Actors → Visuals &amp; Volumes → Stadium Crowd (VAT)</strong> and drop it into your level.</li>
              <li>In <strong>Details Panel</strong>, choose a <strong>Fan Mesh</strong> (built-in primitives or any rigged character mesh — loaded via <code className="font-mono bg-zinc-800 px-1 rounded">StructuredBuffer</code>, zero 16K vertex cap!).</li>
              <li>Optionally assign an <code className="font-mono bg-zinc-800 px-1 rounded">.exanim</code> in <strong>Expert</strong> settings and click <strong>Bake .exvat from Mesh + Anim</strong> to animate all 2,000+ fans in sync/phase-offset.</li>
              <li><strong>Water Reflections:</strong> The VAT crowd pass executes before Water / Planar Reflection and mirrors in 1 instanced draw call into <code className="font-mono bg-zinc-800 px-1 rounded">PlanarReflectionFB</code> so fans accurately reflect and refract on water surfaces.</li>
            </ol>
          </div>

          <div className="grid grid-cols-1 md:grid-cols-2 gap-4">
            <div className="bg-zinc-900/50 border border-zinc-800 p-5 rounded-xl space-y-2">
              <h4 className="text-white font-semibold text-sm">Show Raw Sources &amp; Auto Re-import</h4>
              <p className="text-zinc-400 text-xs leading-relaxed">
                Imported raw <code className="text-zinc-200 font-mono">.fbx</code>/<code className="text-zinc-200 font-mono">.obj</code> files with cooked companions (<code className="text-zinc-200 font-mono">.exmesh</code>/<code className="text-zinc-200 font-mono">.exanim</code>) are hidden by default from Content Browser and Mesh Pickers (including space-to-underscore names like <code className="text-zinc-200 font-mono">great sword idle.fbx</code>). Toggle <strong>Show Raw Sources</strong> in the Content Browser toolbar to view them with a <code className="text-zinc-200 font-mono">[Source]</code> badge. Editing a source file on disk triggers automatic FileWatcher + DDC re-import.
              </p>
            </div>
            <div className="bg-emerald-950/20 border border-emerald-900/30 p-5 rounded-xl space-y-2">
              <h4 className="text-emerald-400 font-semibold text-sm">Automatic Shipping Exclusion</h4>
              <p className="text-zinc-300 text-xs leading-relaxed">
                When running <code className="text-zinc-200 font-mono">EngivixProjectTool package --shipping</code>, <code className="text-zinc-200 font-mono">SmartBuildStripper</code> automatically excludes raw authoring files (<code className="text-zinc-200 font-mono">.fbx</code>, <code className="text-zinc-200 font-mono">.obj</code>, <code className="text-zinc-200 font-mono">.gltf</code>, <code className="text-zinc-200 font-mono">.glb</code>) that have cooked companions, while preserving <code className="text-zinc-200 font-mono">.exmesh</code>, <code className="text-zinc-200 font-mono">.exanim</code>, <code className="text-zinc-200 font-mono">.exskel</code>, <code className="text-zinc-200 font-mono">.exvat</code>, and <code className="text-zinc-200 font-mono">.excue</code>.
              </p>
            </div>
          </div>

          <div className="bg-zinc-900/50 border border-zinc-800 p-5 rounded-xl space-y-2">
            <h4 className="text-white font-semibold text-sm">Dual-Format Animations &amp; <code className="text-sky-400 font-mono">inspect-anim</code> (AI-First)</h4>
            <p className="text-zinc-400 text-xs leading-relaxed">
              Source <code className="text-zinc-200 font-mono">.exanim</code> files stay human/AI-readable JSON while <code className="text-zinc-200 font-mono">DerivedDataCache</code> automatically cooks binary <code className="text-zinc-200 font-mono">ENGANIM1</code> v1 blobs into <code className="text-zinc-200 font-mono">.engivix_ddc/Animations/</code> on load and during <code className="text-zinc-200 font-mono">package</code>. AI agents can inspect any clip or animation folder without dumping thousands of keyframes using <code className="text-zinc-200 font-mono">EngivixProjectTool inspect-anim --anim &lt;file.exanim|dir&gt; [--bones]</code> (or the <code className="text-zinc-200 font-mono">inspect_anim</code> MCP tool).
            </p>
          </div>
        </div>
      )
    }
  ];

  const currentSection = sections.find(s => s.id === activeSection) || sections[0];

  return (
    <div className="min-h-screen bg-[#09090b] text-zinc-100 flex flex-col font-sans">
      {/* Navbar */}
      <header className="sticky top-0 z-50 bg-[#09090b]/80 backdrop-blur-md border-b border-zinc-800/80 px-6 h-16 flex items-center justify-between">
        <div className="flex items-center gap-3">
          <div className="w-8 h-8 rounded-lg bg-gradient-to-tr from-emerald-500 to-sky-500 flex items-center justify-center font-bold text-white shadow-lg shadow-emerald-500/10">
            E
          </div>
          <span className="font-bold tracking-tight text-white text-lg">ENGIVIX</span>
          <span className="text-[10px] uppercase font-mono tracking-widest bg-zinc-800/80 border border-zinc-700/50 px-2 py-0.5 rounded text-emerald-400 font-bold">
            v1.2.0 Release
          </span>
        </div>

        <div className="flex items-center gap-4 text-zinc-400 text-sm">
          <a href="#docs" className="hover:text-white transition-colors">Documentation</a>
          <span className="text-zinc-800">|</span>
          <a
            href="https://github.com/anasx07/Engivix/releases/latest/download/Engivix-Release-Win64.zip"
            className="flex items-center gap-1.5 hover:bg-emerald-500 transition-colors text-white bg-emerald-600 px-3 py-1.5 rounded-lg font-medium"
          >
            Download v1.2.0
          </a>
          <a 
            href="https://github.com/anasx07/Engivix" 
            target="_blank" 
            rel="noopener noreferrer"
            className="flex items-center gap-1.5 hover:text-white transition-colors text-zinc-300 bg-zinc-900 border border-zinc-800 px-3 py-1.5 rounded-lg"
          >
            <svg className="w-4 h-4" viewBox="0 0 24 24" fill="currentColor">
              <path d="M12 .297c-6.63 0-12 5.373-12 12 0 5.303 3.438 9.8 8.205 11.385.6.082.814-.26.814-.577 0-.285-.01-1.04-.015-2.04-3.338.724-4.042-1.61-4.042-1.61C4.422 18.07 3.633 17.7 3.633 17.7c-1.087-.744.084-.729.084-.729 1.205.084 1.838 1.236 1.838 1.236 1.07 1.835 2.809 1.305 3.495.998.108-.776.417-1.305.76-1.605-2.665-.3-5.466-1.332-5.466-5.93 0-1.31.465-2.38 1.235-3.22-.135-.303-.54-1.523.105-3.176 0 0 1.005-.322 3.3 1.23.96-.267 1.98-.399 3-.405 1.02.006 2.04.138 3 .405 2.28-1.552 3.285-1.23 3.285-1.23.645 1.653.24 2.873.12 3.176.765.84 1.23 1.91 1.23 3.22 0 4.61-2.805 5.625-5.475 5.92.42.36.81 1.096.81 2.22 0 1.606-.015 2.896-.015 3.286 0 .315.21.69.825.57C20.565 22.092 24 17.592 24 12.297c0-6.627-5.373-12-12-12"/>
            </svg> GitHub
          </a>
        </div>
      </header>

      {/* Hero Header */}
      <section className="relative overflow-hidden py-20 px-6 border-b border-zinc-800/60 bg-gradient-to-b from-zinc-900/20 via-zinc-950/0 to-[#09090b]">
        {/* Glow Effects */}
        <div className="absolute top-1/4 left-1/4 -translate-x-1/2 -translate-y-1/2 w-[350px] h-[350px] bg-emerald-500/10 blur-[120px] rounded-full pointer-events-none" />
        <div className="absolute top-1/3 right-1/4 translate-x-1/2 -translate-y-1/2 w-[300px] h-[350px] bg-sky-500/10 blur-[100px] rounded-full pointer-events-none" />

        <div className="max-w-5xl mx-auto text-center space-y-6">
          <h1 className="text-4xl sm:text-6xl font-extrabold tracking-tight text-transparent bg-clip-text bg-gradient-to-r from-zinc-100 via-white to-zinc-400 leading-tight">
            High-Performance <br className="hidden sm:block" /> C++ Game Engine
          </h1>
          <p className="max-w-2xl mx-auto text-zinc-400 text-base sm:text-lg leading-relaxed">
            A production-grade, state-of-the-art C++20 engine combining parallel sparse-set ECS scheduling, AAA deferred G-Buffer rendering, Unreal-Style GAS & Blackboard systems, and modular visual editors.
          </p>

          <div className="flex items-center justify-center gap-3">
            <div className="flex items-center gap-1.5 px-3 py-1.5 rounded-full bg-emerald-500/5 border border-emerald-500/20 text-emerald-400 text-xs font-mono">
              <Check className="w-3.5 h-3.5" /> 121 / 121 Tests Passing
            </div>
            <div className="flex items-center gap-1.5 px-3 py-1.5 rounded-full bg-sky-500/5 border border-sky-500/20 text-sky-400 text-xs font-mono">
              <Check className="w-3.5 h-3.5" /> Reversed-Z G-Buffer TAA
            </div>
          </div>
        </div>
      </section>

      {/* Main Documentation Hub */}
      <section id="docs" className="max-w-6xl mx-auto w-full py-12 px-6 grid grid-cols-1 lg:grid-cols-4 gap-8 flex-1">
        
        {/* Sidebar Nav */}
        <aside className="space-y-2">
          <span className="text-[11px] uppercase tracking-wider font-mono text-zinc-500 px-3 block mb-4">
            Subsystems & Docs
          </span>
          <nav className="space-y-1">
            {sections.map((sec) => (
              <button
                key={sec.id}
                onClick={() => setActiveSection(sec.id)}
                className={`w-full flex items-center gap-3 px-3 py-2.5 rounded-lg text-sm font-medium transition-all ${
                  activeSection === sec.id 
                    ? "bg-zinc-800/80 text-white shadow border border-zinc-700/50" 
                    : "text-zinc-400 hover:text-white hover:bg-zinc-900/50 border border-transparent"
                }`}
              >
                {sec.icon}
                {sec.title}
              </button>
            ))}
          </nav>
        </aside>

        {/* Content Panel */}
        <main className="lg:col-span-3 space-y-6">
          <div className="bg-zinc-900/20 border border-zinc-800/80 rounded-2xl p-6 md:p-8 space-y-6 shadow-xl shadow-black/40">
            <div className="space-y-2">
              <span className="text-xs uppercase font-mono tracking-widest text-emerald-400 font-bold">
                Documentation Module
              </span>
              <h2 className="text-2xl md:text-3xl font-bold text-white tracking-tight">
                {currentSection.title}
              </h2>
              <p className="text-zinc-400 text-sm md:text-base leading-relaxed">
                {currentSection.description}
              </p>
            </div>

            <hr className="border-zinc-800" />

            <div>
              {currentSection.content}
            </div>
          </div>
        </main>
      </section>

      {/* Footer */}
      <footer className="border-t border-zinc-800/80 bg-zinc-950 py-8 px-6 text-center text-zinc-500 text-sm">
        <div className="max-w-6xl mx-auto flex flex-col md:flex-row items-center justify-between gap-4">
          <div className="flex items-center gap-2">
            <div className="w-5 h-5 rounded bg-zinc-800 flex items-center justify-center text-[10px] font-bold text-zinc-300">
              E
            </div>
            <span className="text-zinc-400 font-semibold">Engivix Game Engine</span>
          </div>
          <p>© {new Date().getFullYear()} Engivix. All rights reserved. High-Performance C++20 ECS Engine.</p>
        </div>
      </footer>
    </div>
  );
}
