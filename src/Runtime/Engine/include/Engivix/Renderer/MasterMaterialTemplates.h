#pragma once

#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include "Engivix/Renderer/Material.h"
#include "EngivixUI/Editor/GraphNodes/Core/Graph.h"
#include <string>

namespace Engivix {

    enum class EMasterMaterialTemplate {
        StandardPBR = 0,
        GlassWater,
        FoliageWind,
        EmissiveNeon,
        AutoTerrain,
        TranslucentEnergy
    };

    class ENGIVIX_API MasterMaterialTemplates {
    public:
        /**
         * Creates a complete master material file with pre-configured parameters, properties,
         * and a fully wired visual node graph.
         * Saves to destinationDirectory / M_<TemplateName>.exmat.
         */
        static std::string CreateTemplate(EMasterMaterialTemplate templateType,
                                          const std::string& destinationDirectory,
                                          const std::string& customName = "");

        /**
         * Populates an existing MaterialAsset and UI::Graph with verified template nodes and properties.
         */
        static void BuildTemplate(EMasterMaterialTemplate templateType,
                                  Ref<MaterialAsset> material,
                                  Ref<Engivix::UI::Graph> graph);

        static const char* GetTemplateName(EMasterMaterialTemplate type);
        static const char* GetTemplateDescription(EMasterMaterialTemplate type);
    };

}
