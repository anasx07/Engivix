#include <gtest/gtest.h>
#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include "EngivixUI/Runtime/Widgets/Window/SPopup.h"
#include "EngivixUI/Runtime/Widgets/Window/SModalDialog.h"
#include "EngivixUI/Runtime/Animation/AnimGraph.h"

using namespace Engivix::UI;

namespace Engivix {

    class SMockStateWidget : public SWidget {
    public:
        SMockStateWidget() : SWidget() {}
        virtual glm::vec2 computeDesiredSize() const override { return {100, 100}; }
        virtual void onArrangeChildren(const Geometry&) override {}
    };

    TEST(UIAnimationStateTests, RegisterAndTransitionStates) {
        auto widget = SNew(SMockStateWidget)
            .State("Hovered").Scale(1.2f).Opacity(0.8f)
            .State("Pressed").Scale(0.9f)
            .SpringDamping(0.6f)
            .SpringStiffness(100.0f)
            .widget;

        EXPECT_EQ(widget->getVisualState(), "Idle");
        EXPECT_NEAR(widget->getSpringDamping(), 0.6f, 0.001f);
        EXPECT_NEAR(widget->getSpringStiffness(), 100.0f, 0.001f);

        // Transition to Hovered state
        widget->setVisualState("Hovered");
        EXPECT_EQ(widget->getVisualState(), "Hovered");

        // Tick springs, check values move towards Hovered target
        widget->tick(0.016f); // ~1/60s frame
        EXPECT_GT(widget->getScale().x, 1.0f);
        EXPECT_LT(widget->getOpacity(), 1.0f);

        // Transition to Pressed state
        widget->setVisualState("Pressed");
        EXPECT_EQ(widget->getVisualState(), "Pressed");

        widget->tick(0.016f);
        EXPECT_LT(widget->getScale().x, 1.2f); // Scale should start spring-damping towards 0.9f

        // Transition back to Idle state
        widget->setVisualState("Idle");
        EXPECT_EQ(widget->getVisualState(), "Idle");
    }

    TEST(UIAnimationStateTests, PopupSpringTransitions) {
        auto popup = CreateRef<SPopup>();
        popup->slideDirection(EPopupSlideDirection::Up);

        EXPECT_TRUE(popup->needsTick());

        // Show popup
        popup->show({100, 100});
        EXPECT_TRUE(popup->needsTick());
        EXPECT_NEAR(popup->easedProgress(), 0.0f, 0.001f);

        // Tick popup, verify progress increases springy-ly
        popup->tick(0.016f);
        EXPECT_GT(popup->easedProgress(), 0.0f);

        // Hide popup (trigger closing transition)
        popup->hide();
        EXPECT_TRUE(popup->isClosing());

        popup->tick(0.016f);
    }

    TEST(UIAnimationStateTests, ModalDialogSpringTransitions) {
        auto dialog = CreateRef<SModalDialog>();
        
        EXPECT_FALSE(dialog->needsTick());

        dialog->show();
        EXPECT_TRUE(dialog->needsTick());

        dialog->tick(0.016f);

        dialog->close(false);
    }

    TEST(UIAnimationStateTests, AnimGraphStateMachineEvaluation) {
        auto graph = CreateRef<Graph>();

        // 1. Create Idle State Node
        auto idleState = CreateRef<AnimStateNode>("idle_id", "IdleState");
        idleState->stiffness = 100.0f;
        idleState->damping = 10.0f;
        idleState->targetOpacity = 1.0f;
        idleState->targetScale = {1.0f, 1.0f};
        idleState->targetColor = {1.0f, 1.0f, 1.0f, 1.0f};
        graph->addNode(idleState);

        // 2. Create Hovered State Node
        auto hoveredState = CreateRef<AnimStateNode>("hover_id", "HoveredState");
        hoveredState->stiffness = 150.0f;
        hoveredState->damping = 15.0f;
        hoveredState->targetOpacity = 0.8f;
        hoveredState->targetScale = {1.2f, 1.2f};
        hoveredState->targetColor = {1.0f, 0.5f, 0.5f, 1.0f};
        graph->addNode(hoveredState);

        // 3. Create Transition Link
        auto* link = graph->addLink(idleState->outputPins[0].get(), hoveredState->inputPins[0].get());
        ASSERT_NE(link, nullptr);

        // 4. Load State Machine
        AnimStateMachine stateMachine;
        stateMachine.LoadFromGraph(graph);

        EXPECT_EQ(stateMachine.GetCurrentStateName(), "IdleState");
        EXPECT_NEAR(stateMachine.GetOpacity(), 1.0f, 0.001f);
        EXPECT_NEAR(stateMachine.GetScale().x, 1.0f, 0.001f);

        // 5. Fire Transition Trigger
        stateMachine.FireTrigger(link->id);
        EXPECT_EQ(stateMachine.GetCurrentStateName(), "HoveredState");

        // 6. Tick state machine, verify physical spring integration moves variables towards target values
        stateMachine.Tick(0.016f); // ~1/60s frame
        EXPECT_LT(stateMachine.GetOpacity(), 1.0f); // Moving towards 0.8f
        EXPECT_GT(stateMachine.GetScale().x, 1.0f); // Moving towards 1.2f
        EXPECT_LT(stateMachine.GetColor().g, 1.0f); // Color green channel moving towards 0.5f
    }
}
