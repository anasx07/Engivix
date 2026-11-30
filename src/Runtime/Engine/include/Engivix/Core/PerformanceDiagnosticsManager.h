#pragma once

#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/UUID.h"
#include <string>
#include <vector>
#include <functional>
#include <mutex>
#include <memory>

namespace Engivix {

    class Scene;
    class SceneManager;

    enum class DiagnosticSeverity : uint8_t {
        Info,
        Warning,
        Critical
    };

    enum class DiagnosticCategory : uint8_t {
        Texture,
        Mesh,
        Blueprint,
        Lighting,
        Physics,
        Memory
    };

    struct PerformanceAlert {
        std::string Id;
        DiagnosticSeverity Severity = DiagnosticSeverity::Warning;
        DiagnosticCategory Category = DiagnosticCategory::Texture;
        std::string Title;
        std::string Message;
        std::string AssetPath;
        std::string EntityName;
        UUID EntityID = 0;
        std::string SuggestedFix;
        bool HasFixAction = false;
        std::string FixActionLabel;
    };

    class ENGIVIX_API PerformanceDiagnosticsManager {
    public:
        static PerformanceDiagnosticsManager& Get();

        void Initialize();
        void Shutdown();

        // Update loop (runs periodic background checks every few seconds)
        void Update(float deltaTime, SceneManager& sceneManager);

        // Run full diagnostics immediately
        void RunDiagnostics(SceneManager& sceneManager);

        // Query active alerts
        std::vector<PerformanceAlert> GetAlerts() const;
        uint32_t GetWarningCount() const;
        uint32_t GetCriticalCount() const;
        uint32_t GetTotalAlertCount() const;
        bool HasAlerts() const;

        // Manual alert addition / clearing
        void AddAlert(const PerformanceAlert& alert);
        void ClearAlerts();

        // Quick Fix execution
        bool ExecuteFix(const std::string& alertId, SceneManager& sceneManager);

        // Fix all auto-fixable issues in one click ("Fix My FPS")
        uint32_t FixAllFPSIssues(SceneManager& sceneManager);

        // Individual scanner routines (public for unit testing)
        std::vector<PerformanceAlert> ScanTextures();
        std::vector<PerformanceAlert> ScanMeshes(Scene* scene);
        std::vector<PerformanceAlert> ScanDenseMeshClusters(Scene* scene);
        std::vector<PerformanceAlert> ScanBlueprints(Scene* scene);
        std::vector<PerformanceAlert> ScanSceneLighting(Scene* scene);

        // Diagnostics configuration
        void SetCheckInterval(float seconds) { m_CheckInterval = seconds; }
        float GetCheckInterval() const { return m_CheckInterval; }
        void SetEnabled(bool enabled) { m_Enabled = enabled; }
        bool IsEnabled() const { return m_Enabled; }

        // Threshold configurations
        void SetMeshHighPolyThreshold(uint32_t count) { m_MeshHighPolyThreshold = count; }
        uint32_t GetMeshHighPolyThreshold() const { return m_MeshHighPolyThreshold; }

        void SetTextureNoMipmapVramThresholdMB(uint32_t mb) { m_TextureNoMipmapVramThresholdMB = mb; }
        uint32_t GetTextureNoMipmapVramThresholdMB() const { return m_TextureNoMipmapVramThresholdMB; }

        void SetBlueprintTickHeavyNodeThreshold(uint32_t count) { m_BlueprintTickHeavyNodeThreshold = count; }
        uint32_t GetBlueprintTickHeavyNodeThreshold() const { return m_BlueprintTickHeavyNodeThreshold; }

        void SetDenseMeshClusterThreshold(uint32_t count) { m_DenseMeshClusterThreshold = count; }
        uint32_t GetDenseMeshClusterThreshold() const { return m_DenseMeshClusterThreshold; }

        static std::string FormatNumber(uint64_t num);

    private:
        PerformanceDiagnosticsManager() = default;
        ~PerformanceDiagnosticsManager() = default;

        void RecalculateCounts();

    private:
        mutable std::mutex m_Mutex;
        std::vector<PerformanceAlert> m_Alerts;
        uint32_t m_WarningCount = 0;
        uint32_t m_CriticalCount = 0;

        bool m_Enabled = true;
        float m_CheckInterval = 3.0f; // Every 3 seconds
        float m_Timer = 0.0f;

        uint32_t m_MeshHighPolyThreshold = 50000;              // 50k vertices
        uint32_t m_TextureNoMipmapVramThresholdMB = 32;        // 32MB VRAM without mipmaps
        uint32_t m_BlueprintTickHeavyNodeThreshold = 8;         // 8 nodes or loops on tick
        uint32_t m_DenseMeshClusterThreshold = 8;               // 8+ nearby small meshes suggest merging
    };

}
