#include <gtest/gtest.h>
#include "Engivix/UI/IGUI.h"
#include "EngivixUI/Runtime/Data/Reactive.h"
#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Core/Geometry/Geometry.h"
#include "EngivixUI/Runtime/Core/Context/PaintContext.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Data/Event.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include "EngivixUI/Runtime/Widgets/Data/SGridView.h"
#include "EngivixUI/Runtime/Widgets/Data/SVirtualizedList.h"
#include "EngivixUI/Runtime/Widgets/Data/SVirtualList.h"
#include "EngivixUI/Runtime/Widgets/Data/STimeline.h"
#include "EngivixUI/Runtime/Widgets/Dialog/SFormDialog.h"
#include "EngivixUI/Runtime/Widgets/Layout/SDivider.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Input/SCheckbox.h"
#include "EngivixUI/Runtime/Widgets/Input/SComboBox.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenu.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenuItem.h"
#include "EngivixUI/Runtime/Widgets/Layout/STabView.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBar.h"
#include "EngivixUI/Runtime/Widgets/Input/SSliderField.h"
#include "EngivixUI/Runtime/Widgets/Window/SModalDialog.h"
#include "EngivixUI/Runtime/Animation/Animation.h"
#include <cmath>
#include "EngivixUI/Runtime/Managers/WindowManager.h"
#include "EngivixUI/Runtime/Managers/LayoutManager.h"
#include "EngivixUI/Runtime/Managers/PopupManager.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"
#include "EngivixUI/Runtime/Input/InputGlyphManager.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIInputProvider.h"
#include "Engivix/Input.h"
#include "EngivixUI/Runtime/Renderer/EngineUIRenderer.h"
#include "EngivixUI/Runtime/Widgets/Input/SVectorInput.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/Service.h"
#include "Engivix/Core/CommandHistory.h"
#include "Engivix/Core/UUID.h"
#include <memory>

using namespace Engivix::UI;

namespace Engivix {

    // Helper mock widget to test abstract SWidget operations
    class SMockWidget : public SWidget {
    public:
        using SWidget::m_geometry;
        using SWidget::m_layoutDirty;
        using SWidget::m_paintDirty;
        using SWidget::m_sizeDirty;
        using SWidget::m_visibility;

        SMockWidget() : SWidget() {}

        virtual glm::vec2 computeDesiredSize() const override {
            return {120.0f, 80.0f};
        }

        virtual void onArrangeChildren(const Geometry& allottedGeometry) override {}
    };

    TEST(EngivixUITests, ReactiveSystemNotifications) {
        TReactive<int> val(10);
        EXPECT_EQ(val.Get(), 10);

        int triggerCount = 0;
        int lastVal = 0;
        
        // Test basic subscription
        auto sub = val.Subscribe([&](int newValue) {
            triggerCount++;
            lastVal = newValue;
        }, false); // Do not invoke immediately

        EXPECT_EQ(triggerCount, 0);

        // Test value modification triggering notification
        val.Set(42);
        EXPECT_EQ(triggerCount, 1);
        EXPECT_EQ(lastVal, 42);

        // Test redundant value setting (should not notify)
        val.Set(42);
        EXPECT_EQ(triggerCount, 1);

        // Test unsubscribe / FSubscription RAII release
        sub.Unsubscribe();
        val.Set(100);
        EXPECT_EQ(triggerCount, 1); // Stays at 1, unsubscribed successfully
    }

    TEST(EngivixUITests, ReactiveSystemReentrancySafety) {
        TReactive<int> val(5);
        int recursionCount = 0;

        // Subscriber callback modifies the same reactive value (reentrancy check)
        auto sub = val.Subscribe([&](int newValue) {
            recursionCount++;
            if (recursionCount < 5) {
                val.Set(newValue + 1); // Nested Set should be blocked by our isNotifying guard!
            }
        }, false);

        val.Set(6);
        
        // Without reentrancy guard, this would cause infinite recursion / stack overflow.
        // With guard, the nested Set is blocked, so recursionCount remains exactly 1!
        EXPECT_EQ(recursionCount, 1);
        EXPECT_EQ(val.Get(), 7); // Value is set to 7, but nested notify is blocked!
    }

    TEST(EngivixUITests, SWidgetLayoutSizingAndDirtying) {
        auto widget = std::make_shared<SMockWidget>();
        EXPECT_TRUE(widget->m_sizeDirty);

        // First evaluation should compute and cache size
        auto sizePair = widget->getDesiredSizeAndChanged();
        EXPECT_EQ(sizePair.first.x, 120.0f);
        EXPECT_EQ(sizePair.first.y, 80.0f);
        EXPECT_TRUE(sizePair.second); // Size changed since first init
        EXPECT_FALSE(widget->m_sizeDirty);

        // Second evaluation (without dirtying) should return cached and indicate no changes
        auto sizePair2 = widget->getDesiredSizeAndChanged();
        EXPECT_EQ(sizePair2.first.x, 120.0f);
        EXPECT_FALSE(sizePair2.second); // Not changed

        // Clear layoutDirty to simulate completed layout pass
        widget->m_layoutDirty = false;

        // Invalidate layout should dirty size flag
        widget->invalidate(SWidget::EInvalidateReason::Layout, false);
        EXPECT_TRUE(widget->m_sizeDirty);
    }

    TEST(EngivixUITests, SWidgetInvalidationPropagation) {
        auto widget = std::make_shared<SMockWidget>();
        widget->m_layoutDirty = false;
        widget->m_paintDirty = false;

        // Paint invalidation should only dirty paint flag
        widget->invalidate(SWidget::EInvalidateReason::Paint, false);
        EXPECT_FALSE(widget->m_layoutDirty);
        EXPECT_TRUE(widget->m_paintDirty);

        // Layout invalidation should only dirty layout (and size) flags under granular model
        widget->m_paintDirty = false;
        widget->invalidate(SWidget::EInvalidateReason::Layout, false);
        EXPECT_TRUE(widget->m_layoutDirty);
        EXPECT_FALSE(widget->m_paintDirty);
    }

    TEST(EngivixUITests, SWidgetInteractiveFocusState) {
        auto widget = std::make_shared<SMockWidget>();
        
        // Default widgets are not focusable
        EXPECT_FALSE(widget->isFocusable());
        EXPECT_FALSE(widget->isFocused());

        // Configure focusable state (allocates GetInputState on-demand)
        widget->setFocusable(true);
        EXPECT_TRUE(widget->isFocusable());

        // Simulate focus gained and lost
        widget->onFocusGained();
        EXPECT_TRUE(widget->isFocused());

        widget->onFocusLost();
        EXPECT_FALSE(widget->isFocused());
    }

    TEST(EngivixUITests, OutlinerGeometryAndTextDebugging) {
        auto outliner = SNew(STreeView);
        FTreeViewStyle style;
        style.ShowOutlinerColumns = true;
        outliner->style(style);
        
        auto node = CreateRef<FTreeNode>("1", "Directional Light");
        node->icon = "sun";
        node->attributes["type"] = "DirectionalLight";
        outliner->addRoot(node);
        
        Geometry geo;
        geo.render.size = { 206.0f, 400.0f };
        geo.render.isValid = true;
        geo.lifecycle = WidgetLifecycle::LayoutValid;
        outliner->arrangeChildren(geo);
        
        std::cout << "DEBUG: outliner geo size = (" << outliner->getGeometry().size().x << ", " << outliner->getGeometry().size().y << ")" << std::endl;
        std::cout << "DEBUG: scrollbox geo size = (" << outliner->getScrollBox()->getGeometry().size().x << ", " << outliner->getScrollBox()->getGeometry().size().y << ")" << std::endl;
        std::cout << "DEBUG: scrollbox allotted size = (" << outliner->getScrollBox()->getAllottedGeometry().size().x << ", " << outliner->getScrollBox()->getAllottedGeometry().size().y << ")" << std::endl;
        std::cout << "DEBUG: treeContent geo size = (" << outliner->getScrollBox()->getContentWidget()->getGeometry().size().x << ", " << outliner->getScrollBox()->getContentWidget()->getGeometry().size().y << ")" << std::endl;
        std::cout << "DEBUG: treeContent geo pos = (" << outliner->getScrollBox()->getContentWidget()->getGeometry().absolutePosition().x << ", " << outliner->getScrollBox()->getContentWidget()->getGeometry().absolutePosition().y << ")" << std::endl;
    }

    class STestCompound : public SCompoundWidget {
    public:
        void setTestContent(Ref<SWidget> child) {
            setContent(child);
        }
    };


    TEST(EngivixUITests, HitTestClipping_ParentBoundsClipping) {
        auto parent = CreateRef<STestCompound>();
        auto child = CreateRef<SMockWidget>();
        parent->setTestContent(child);

        Geometry parentGeo(glm::vec2(10.0f, 10.0f), glm::vec2(100.0f, 100.0f));
        parent->arrangeChildren(parentGeo);

        Geometry childGeo(glm::vec2(50.0f, 50.0f), glm::vec2(100.0f, 100.0f));
        child->arrangeChildren(childGeo);

        // Point inside both parent and child (e.g. 60, 60)
        glm::vec2 insidePoint(60.0f, 60.0f);
        EXPECT_EQ(parent->hitTestChildren(insidePoint), child);

        // Point inside child (120, 120) but outside parent bounds (10..110)
        glm::vec2 outsideParentPoint(120.0f, 120.0f);
        EXPECT_TRUE(child->containsPoint(outsideParentPoint));

        // When clipToBounds is true (UE5 Slate standard for panels & scrollboxes)
        parent->clipToBounds(true);
        EXPECT_EQ(parent->hitTestChildren(outsideParentPoint), nullptr);

        // When clipToBounds is false, hit test falls through to unclipped child
        parent->clipToBounds(false);
        EXPECT_EQ(parent->hitTestChildren(outsideParentPoint), child);
    }

    TEST(EngivixUITests, CursorManagement_BubblingAndOverride) {
        auto parent = CreateRef<STestCompound>();
        auto child = CreateRef<SMockWidget>();
        parent->setTestContent(child);

        // Initially child has None and bubbles up to root Arrow
        EXPECT_EQ(child->getEffectiveCursor(), ECursorType::Arrow);

        // Parent sets custom cursor (e.g. ResizeLeftRight)
        parent->setCursor(ECursorType::ResizeLeftRight);
        // Child has no cursor set -> bubbles up to parent cursor
        EXPECT_EQ(child->getEffectiveCursor(), ECursorType::ResizeLeftRight);

        // Child explicitly sets cursor (e.g. Hand)
        child->setCursor(ECursorType::Hand);
        // Child's own cursor overrides parent's
        EXPECT_EQ(child->getEffectiveCursor(), ECursorType::Hand);

        // Reset child to None -> bubbles back to parent's ResizeLeftRight
        child->setCursor(ECursorType::None);
        EXPECT_EQ(child->getEffectiveCursor(), ECursorType::ResizeLeftRight);
    }

    class SScrollTestContent : public SWidget {
    public:
        virtual glm::vec2 computeDesiredSize() const override {
            return {200.0f, 1000.0f};
        }
        virtual void onArrangeChildren(const Geometry& allottedGeometry) override {}
    };

    TEST(EngivixUITests, ScrollBox_SpringPhysicsAndMomentum) {
        auto scrollBox = CreateRef<SScrollBox>();
        auto content = CreateRef<SScrollTestContent>();
        scrollBox->setContent(content);

        Geometry geo(glm::vec2(0.0f, 0.0f), glm::vec2(200.0f, 300.0f));
        scrollBox->arrangeChildren(geo);

        EXPECT_EQ(scrollBox->getScrollOffset(), 0.0f);
        EXPECT_EQ(scrollBox->getContentSize(), 1000.0f);
        EXPECT_EQ(scrollBox->getViewportSize(), 300.0f);

        // Trigger spring scroll
        scrollBox->smoothScrollBy(150.0f);
        EXPECT_TRUE(scrollBox->needsTick());

        // Step physics tick
        scrollBox->onTick(0.016f);
        EXPECT_GT(scrollBox->getScrollOffset(), 0.0f);

        // Further ticks converge smoothly towards target offset
        for (int i = 0; i < 120 && scrollBox->needsTick(); ++i) {
            scrollBox->onTick(0.016f);
        }
        EXPECT_NEAR(scrollBox->getScrollOffset(), 150.0f, 0.5f);
    }

    TEST(EngivixUITests, GridView_MarqueeSelection) {
        auto grid = CreateRef<SGridView<std::string>>();
        grid->cellSize(60.0f, 60.0f);
        grid->columns(2);
        grid->gap(10.0f);
        grid->onGenerateCell([](int row, int col, const std::string& item) {
            return CreateRef<SMockWidget>();
        });
        std::vector<std::string> testItems = {"A", "B", "C", "D", "E", "F"};
        grid->items(testItems);
        grid->construct();

        Geometry geo(glm::vec2(0.0f, 0.0f), glm::vec2(200.0f, 300.0f));
        grid->arrangeChildren(geo);

        EXPECT_FALSE(grid->isMarqueeSelecting());
        EXPECT_EQ(grid->getSelectedItems().size(), 0u);

        // Simulate mouse down on background
        FMouseEvent downEvent;
        downEvent.button = EKeys::LeftMouseButton;
        downEvent.position = glm::vec2(5.0f, 5.0f);
        grid->onMouseButtonDown(geo, downEvent);

        // Simulate mouse drag > 4px threshold to activate marquee
        FMouseEvent moveEvent;
        moveEvent.position = glm::vec2(140.0f, 140.0f);
        grid->onMouseMove(geo, moveEvent);

        EXPECT_TRUE(grid->isMarqueeSelecting());
        // Cells intersecting box (5, 5) to (140, 140) are selected
        EXPECT_GT(grid->getSelectedItems().size(), 0u);
        EXPECT_TRUE(grid->isItemSelected(0));

        // Release mouse
        FMouseEvent upEvent;
        upEvent.button = EKeys::LeftMouseButton;
        upEvent.position = glm::vec2(140.0f, 140.0f);
        grid->onMouseButtonUp(geo, upEvent);

        EXPECT_FALSE(grid->isMarqueeSelecting());
        // Selection remains preserved after marquee release
        EXPECT_GT(grid->getSelectedItems().size(), 0u);
    }

    TEST(EngivixUITests, FormDialog_Layout) {
        Ref<SFormDialog> dialog;
        SAssignNew(dialog, SFormDialog);
        dialog->title("Create Blueprint").size({400, 260});
        
        auto nameInput = SNew(SEditableText).text("NewBlueprint");
        auto classInput = SNew(SComboBox);
        classInput->addItem("Actor");
        classInput->selectIndex(0);
        
        dialog->addInputSection("Name:", nameInput);
        dialog->addInputSection("Base Class:", classInput);
        dialog->addAction("Cancel", [](){});
        dialog->addAction("Create", [](){});
        
        // Force animation progress to 1.0f
        dialog->onTick(1.0f);
        
        Geometry geo(glm::vec2(0.0f, 0.0f), glm::vec2(1920.0f, 1080.0f));
        dialog->arrangeChildren(geo);
        
        float classInputBottom = classInput.widget->getGeometry().absolutePosition().y + classInput.widget->getGeometry().size().y;

        // Find buttons inside dialog
        std::vector<Ref<SWidget>> allWidgets;
        std::function<void(Ref<SWidget>)> collect = [&](Ref<SWidget> w) {
            if (!w) return;
            allWidgets.push_back(w);
            w->onVisitChildren(collect);
        };
        collect(dialog);
        for (auto& w : allWidgets) {
            if (auto btn = dynamic_pointer_cast<SButton>(w)) {
                EXPECT_GE(btn->getGeometry().absolutePosition().y, classInputBottom);
            }
        }
    }

    TEST(EngivixUITests, STabView_DynamicTabMutation) {
        auto tabView = SNew(STabView);
        tabView.widget->addTab("Tab 0", "icon0", SNew(SBox));
        tabView.widget->addTab("Tab 1", "icon1", SNew(SBox));
        tabView.widget->addTab("Tab 2", "icon2", SNew(SBox));

        EXPECT_EQ(tabView.widget->getTabCount(), 3);
        EXPECT_EQ(tabView.widget->getActiveTab(), 0);
        EXPECT_EQ(tabView.widget->getTabs()[0].label, "Tab 0");
        EXPECT_EQ(tabView.widget->getTabs()[1].label, "Tab 1");
        EXPECT_EQ(tabView.widget->getTabs()[2].label, "Tab 2");

        // Test setTabLabel
        tabView.widget->setTabLabel(1, "Renamed Tab 1");
        EXPECT_EQ(tabView.widget->getTabs()[1].label, "Renamed Tab 1");

        // Track tab changes
        int oldChanged = -1;
        int newChanged = -1;
        tabView.widget->onTabChanged([&](int oldIdx, int newIdx) {
            oldChanged = oldIdx;
            newChanged = newIdx;
        });

        // Test activeTab
        tabView.widget->activeTab(2);
        EXPECT_EQ(tabView.widget->getActiveTab(), 2);
        EXPECT_EQ(oldChanged, 0);
        EXPECT_EQ(newChanged, 2);

        // Test removeTab shifting active index when removing earlier tab
        tabView.widget->removeTab(0);
        EXPECT_EQ(tabView.widget->getTabCount(), 2);
        EXPECT_EQ(tabView.widget->getTabs()[0].label, "Renamed Tab 1");
        EXPECT_EQ(tabView.widget->getTabs()[1].label, "Tab 2");
        // Active was at index 2, should shift down to index 1
        EXPECT_EQ(tabView.widget->getActiveTab(), 1);

        // Test remove active tab clamps and triggers onTabChanged
        tabView.widget->removeTab(1); // removing current active tab (Tab 2)
        EXPECT_EQ(tabView.widget->getTabCount(), 1);
        EXPECT_EQ(tabView.widget->getActiveTab(), 0);
        EXPECT_EQ(newChanged, 0);
    }

    TEST(EngivixUITests, SModalDialog_LayoutPaintAndHitTestWorksOnShow) {
        Ref<SModalDialog> modal;
        SAssignNew(modal, SModalDialog)
            .title("Crash Recovery")
            .size(glm::vec2(540.0f, 255.0f));
        auto contentBox = SNew(SBorder);
        modal->setContent(contentBox);

        FWindowManager wm;
        wm.addWindow(modal);
        modal->setVisibility(EVisibility::Visible);

        // Simulate several frames of tick + arrange like UIBackend::tick / buildFrame
        for (int i = 0; i < 10; ++i) {
            wm.tick(0.016f);
            wm.arrange({ 2560.0f, 1369.0f }, 1.0f);
        }

        EXPECT_TRUE(modal->getBoxGeometry().isRenderValid());
        EXPECT_GT(modal->getBoxGeometry().size().x, 100.0f);
        EXPECT_GT(modal->getBoxGeometry().size().y, 100.0f);
        EXPECT_EQ(wm.hitTest({ 100.0f, 100.0f }), modal);
    }

    TEST(EngivixUITests, FSpring_RemainsStableAndConvergesAtLowFPS) {
        for (float dt : { 0.05f, 0.0588f, 0.10f, 0.25f }) {
            FSpring1D s1{ 0.0f, 1.0f, 0.0f, true };
            FSpring2D s2{ glm::vec2(0.0f), glm::vec2(1.0f, 2.0f), glm::vec2(0.0f), true };
            FSpring4D s4{ glm::vec4(0.0f), glm::vec4(1.0f), glm::vec4(0.0f), true };
            Spring sScalar(650.0f, 2.0f * 0.88f * std::sqrt(650.0f), 1.0f);
            sScalar.target = 1.0f;

            for (int frame = 0; frame < 60; ++frame) {
                s1.update(dt, 650.0f, 0.88f);
                s2.update(dt, 650.0f, 0.88f);
                s4.update(dt, 650.0f, 0.88f);
                sScalar.update(dt);

                ASSERT_TRUE(std::isfinite(s1.current));
                ASSERT_GE(s1.current, 0.0f);
                ASSERT_LE(s1.current, 1.15f);
                ASSERT_TRUE(std::isfinite(s2.current.x) && std::isfinite(s2.current.y));
                ASSERT_TRUE(std::isfinite(s4.current.x) && std::isfinite(s4.current.w));
                ASSERT_TRUE(std::isfinite(sScalar.current));
                ASSERT_GE(sScalar.current, 0.0f);
                ASSERT_LE(sScalar.current, 1.15f);
            }

            EXPECT_NEAR(s1.current, 1.0f, 0.005f);
            EXPECT_FALSE(s1.active);
            EXPECT_NEAR(s2.current.x, 1.0f, 0.005f);
            EXPECT_NEAR(s2.current.y, 2.0f, 0.005f);
            EXPECT_NEAR(s4.current.w, 1.0f, 0.005f);
            EXPECT_NEAR(sScalar.current, 1.0f, 0.005f);
        }
    }

    TEST(EngivixUITests, SModalDialog_LowFPS17HzDoesNotExplodeOrTrapInput) {
        Ref<SModalDialog> modal;
        SAssignNew(modal, SModalDialog)
            .title("Crash Recovery — Session Preserved")
            .size(glm::vec2(540.0f, 255.0f));
        auto contentBox = SNew(SBorder);
        modal->setContent(contentBox);

        bool resultCalled = false;
        bool acceptedResult = true;
        modal->onResult([&](bool accepted) {
            resultCalled = true;
            acceptedResult = accepted;
        });

        FWindowManager wm;
        wm.addWindow(modal);
        modal->setVisibility(EVisibility::Visible);
        modal->show(); // Starts FSpring1D animation (650 stiffness, 0.88 damping)

        // Simulate 17 FPS frames (dt = 0.0588s, clamped to 0.05f inside onTick) matching real Editor viewport load
        for (int i = 0; i < 20; ++i) {
            wm.tick(0.0588f);
            wm.arrange({ 2560.0f, 1369.0f }, 1.0f);
        }

        const Geometry& boxGeo = modal->getBoxGeometry();
        ASSERT_TRUE(boxGeo.isRenderValid());
        ASSERT_TRUE(std::isfinite(boxGeo.absolutePosition().x));
        ASSERT_TRUE(std::isfinite(boxGeo.absolutePosition().y));
        ASSERT_TRUE(std::isfinite(boxGeo.size().x));
        ASSERT_TRUE(std::isfinite(boxGeo.size().y));
        EXPECT_NEAR(boxGeo.size().x, 540.0f, 5.0f);
        EXPECT_NEAR(boxGeo.size().y, 255.0f, 5.0f);
        EXPECT_GT(boxGeo.absolutePosition().x, 900.0f);
        EXPECT_GT(boxGeo.absolutePosition().y, 400.0f);

        // Clicking overlay outside the centered dialog box must dismiss it cleanly, not return Unhandled
        FInputRouter router;
        Ref<SWidget> hit = wm.hitTest({ 20.0f, 12.0f });
        ASSERT_EQ(hit, modal);
        EXPECT_TRUE(router.onMouseButtonDown(EKeys::LeftMouseButton, { 20.0f, 12.0f }, hit));

        // Step close animation at 17 FPS and confirm result callback & collapse
        for (int i = 0; i < 20; ++i) {
            wm.tick(0.0588f);
        }
        EXPECT_TRUE(resultCalled);
        EXPECT_FALSE(acceptedResult);
        EXPECT_EQ(modal->getVisibility(), EVisibility::Collapsed);
    }

    TEST(EngivixUITests, PackageProjectFormDialog_LayoutAndPaintAfterMenuClick) {
        FWindowManager wm;
        Ref<SFormDialog> openedDialog;
        Ref<SEditableText> openedOutputInput;
        Ref<SComboBox> openedConfigCombo;

        auto menu = SNew(SMenu);
        auto item = SNew(SMenuItem).label("Package Project (Windows)...").onClicked([&]() {
            auto dialog = CreateRef<SFormDialog>();
            dialog->construct();
            dialog->title("Package Project - Windows (x64)");
            dialog->size({ 580.0f, 520.0f });

            auto configCombo = SNew(SComboBox);
            configCombo->heightOverride(26.0f);
            configCombo->addItem("Development (Debug, Console & Validation)");
            configCombo->addItem("Shipping (Release, Fast, No Console)");
            configCombo->addItem("Both (Development + Shipping)");
            configCombo->selectIndex(2);

            auto rhiCombo = SNew(SComboBox);
            rhiCombo->heightOverride(26.0f);
            rhiCombo->addItem("Direct3D 12 (Recommended)");
            rhiCombo->addItem("Vulkan (Cross-Platform)");
            rhiCombo->selectIndex(0);

            auto chkDx12 = SNew(SCheckbox).isChecked(true).label("Direct3D 12 (SM6 / DXR)");
            auto chkVulkan = SNew(SCheckbox).isChecked(true).label("Vulkan");
            auto chkDx11 = SNew(SCheckbox).isChecked(true).label("Direct3D 11");

            auto levelCombo = SNew(SComboBox);
            levelCombo->heightOverride(26.0f);
            levelCombo->addItem("MainMenu.exlvl");
            levelCombo->selectIndex(0);

            const std::string defaultOutput = "C:/Users/anasr/Documents/Engivix/Projects/RollingCubeGame/build";
            auto outputInput = CreateRef<SEditableText>();
            outputInput->text(defaultOutput);
            auto browseBtn = CreateRef<SButton>();
            browseBtn->text("Browse...").secondary();
            auto resetBtn = CreateRef<SButton>();
            resetBtn->text("Default").secondary();

            auto rhiCard = CreateRef<SBorder>();
            rhiCard->p(12.0f).cornerRadius(6.0f);
            {
                auto sep = CreateRef<SDivider>();
                sep->thickness(1.0f);
                auto box = SNew(SVerticalBox).spacing(8)
                    + vSlot().autoHeight()[ sep ]
                    + vSlot().autoHeight()[
                        SNew(SHorizontalBox).spacing(10).vCenter()
                        + hSlot().basis(125.0f).vCenter()[ SNew(STextBlock).text("Default RHI:").bold().fontSize(12) ]
                        + hSlot().fill()[ rhiCombo ]
                    ]
                    + vSlot().autoHeight()[
                        SNew(SHorizontalBox).spacing(10).vCenter()
                        + hSlot().basis(125.0f)[ SNew(STextBlock).text("Targeted RHIs:").bold().fontSize(12) ]
                        + hSlot().fill()[
                            SNew(SHorizontalBox).spacing(12)
                            + hSlot().autoWidth()[ chkDx12 ]
                            + hSlot().autoWidth()[ chkVulkan ]
                            + hSlot().autoWidth()[ chkDx11 ]
                        ]
                    ];
                rhiCard->setContent(box.widget);
            }

            auto outputFrame = CreateRef<SBorder>();
            outputFrame->p(6.0f, 3.0f);
            outputFrame->heightOverride(26.0f);
            outputFrame->setContent(outputInput);

            auto outputCard = CreateRef<SBorder>();
            outputCard->p(12.0f).cornerRadius(6.0f);
            {
                auto box = SNew(SVerticalBox).spacing(8)
                    + vSlot().autoHeight()[
                        SNew(SHorizontalBox).spacing(10).vCenter()
                        + hSlot().basis(125.0f).vCenter()[ SNew(STextBlock).text("Build Config:").bold().fontSize(12) ]
                        + hSlot().fill()[ configCombo ]
                    ]
                    + vSlot().autoHeight()[
                        SNew(SHorizontalBox).spacing(10).vCenter()
                        + hSlot().basis(125.0f).vCenter()[ SNew(STextBlock).text("Startup Level:").bold().fontSize(12) ]
                        + hSlot().fill()[ levelCombo ]
                    ]
                    + vSlot().autoHeight()[
                        SNew(SHorizontalBox).spacing(10).vCenter()
                        + hSlot().basis(125.0f).vCenter()[ SNew(STextBlock).text("Output Folder:").bold().fontSize(12) ]
                        + hSlot().fill()[ outputFrame ]
                        + hSlot().autoWidth()[ browseBtn ]
                        + hSlot().autoWidth()[ resetBtn ]
                    ];
                outputCard->setContent(box.widget);
            }

            auto formBox = SNew(SVerticalBox).spacing(10)
                + vSlot().autoHeight()[ rhiCard ]
                + vSlot().autoHeight()[ outputCard ];

            WeakRef<SFormDialog> weakDlg = dialog;
            dialog->addWidgetSection(formBox.widget);
            dialog->addAction("Cancel", [weakDlg]() {
                if (auto d = weakDlg.Lock()) d->close(false);
            });
            dialog->addAction("Package Project", [weakDlg]() {
                if (auto d = weakDlg.Lock()) d->close(true);
            }, true);

            // AsShared() MUST succeed when allocated via CreateRef<SFormDialog>() so SModalDialog::show() registers it
            ASSERT_NE(dialog->AsShared(), nullptr);
            dialog->show();
            wm.addWindow(dialog->AsShared());
            openedDialog = dialog;
            openedOutputInput = outputInput;
            openedConfigCombo = configCombo.widget;
        });
        menu->addItem(item.widget);
        menu->show({ 100.0f, 30.0f });
        PopupManager::get().layout({ 1920.0f, 1080.0f });

        Geometry itemGeo = item.widget->getGeometry();
        glm::vec2 clickPos = itemGeo.absolutePosition() + glm::vec2(10.0f, 10.0f);
        item.widget->onMouseEnter(itemGeo, FMouseEvent(EKeys::LeftMouseButton, clickPos));
        item.widget->onMouseButtonDown(itemGeo, FMouseEvent(EKeys::LeftMouseButton, clickPos));
        item.widget->onMouseButtonUp(itemGeo, FMouseEvent(EKeys::LeftMouseButton, clickPos));

        ASSERT_NE(openedDialog, nullptr);
        ASSERT_NE(openedOutputInput, nullptr);
        ASSERT_NE(openedConfigCombo, nullptr);
        EXPECT_EQ(openedConfigCombo->getSelectedIndex(), 2);
        EXPECT_TRUE(openedOutputInput->getText().ends_with("/build"));
        ASSERT_EQ(wm.getWindows().size(), 1u);
        EXPECT_EQ(openedDialog->getVisibility(), EVisibility::Visible);

        for (int i = 0; i < 12; ++i) {
            wm.tick(0.016f);
            wm.arrange({ 1920.0f, 1080.0f }, 1.0f);
        }

        const Geometry& boxGeo = openedDialog->getBoxGeometry();
        EXPECT_TRUE(boxGeo.isRenderValid());
        EXPECT_GE(boxGeo.size().x, 575.0f);
        EXPECT_GE(boxGeo.size().y, 515.0f);
        EXPECT_EQ(wm.hitTest({ 50.0f, 50.0f }), openedDialog);

        PopupManager::get().dismissOpenPopups();
        wm.removeWindow(openedDialog);
        openedDialog.reset();
    }

    TEST(EngivixUITests, InputGlyph_IgnoresIdleTriggersAndDrift_SwitchesOnRealInput) {
        struct ScopedHeadless : IUIInputProvider {
            bool IsApplicationFocused() const override { return Input::IsApplicationFocused(); }
            bool HasKeyboardMouseActivity() const override { return Input::HasKeyboardMouseActivity(); }
            bool IsGamepadConnected(int slot) const override { return Input::IsGamepadConnected(slot); }
            bool IsGamepadButtonPressed(int slot, int button) const override { return Input::IsGamepadButtonPressed(slot, button); }
            float GetGamepadAxis(int slot, int axis) const override { return Input::GetGamepadAxis(slot, axis); }
            std::string GetGamepadName(int slot) const override { return Input::GetGamepadName(slot); }
            std::vector<KeyCode> GetActionKeys(const std::string& actionName) const override { return Input::GetActionKeys(actionName); }
            std::vector<int> GetActionGamepadButtons(const std::string& actionName) const override { return Input::GetActionGamepadButtons(actionName); }

            ScopedHeadless() {
                Input::SetHeadlessMode(true);
                SetUIInputProvider(this);
                FInputGlyphManager::Get().ResetAutoDetection();
            }
            ~ScopedHeadless() override {
                SetUIInputProvider(nullptr);
                FInputGlyphManager::Get().ResetAutoDetection();
                Input::SetHeadlessMode(false);
            }
        } guard;

        auto& mgr = FInputGlyphManager::Get();
        EXPECT_EQ(mgr.GetActiveDevice(), EInputDeviceType::KeyboardMouse);

        // Simulate connected Xbox controller with startup XInput drift (0.0 -> 0.37 -> 0.48),
        // idle triggers = 0.0f, and a 1-frame transient bit glitch — must NOT switch away from KeyboardMouse.
        GamepadState gp{};
        gp.Connected = true;
        gp.Name = "XInput Gamepad (GLFW)";
        gp.Axes[static_cast<size_t>(GamepadAxis::LeftTrigger)] = 0.0f;
        gp.Axes[static_cast<size_t>(GamepadAxis::RightTrigger)] = 0.0f;

        const float driftProfile[] = { 0.0f, 0.37f, 0.48f, 0.48f, 0.48f };
        for (float drift : driftProfile) {
            gp.Axes[static_cast<size_t>(GamepadAxis::LeftX)] = drift;
            Input::BeginHeadlessFrame();
            Input::InjectGamepadState(0, gp);
            mgr.Tick(0.10f);
            EXPECT_EQ(mgr.GetActiveDevice(), EInputDeviceType::KeyboardMouse);
        }

        // Single-frame button glitch after settle must be ignored
        gp.Buttons[static_cast<size_t>(GamepadButton::LeftThumb)] = true;
        Input::BeginHeadlessFrame();
        Input::InjectGamepadState(0, gp);
        mgr.Tick(0.05f);
        EXPECT_EQ(mgr.GetActiveDevice(), EInputDeviceType::KeyboardMouse);
        gp.Buttons[static_cast<size_t>(GamepadButton::LeftThumb)] = false;
        Input::BeginHeadlessFrame();
        Input::InjectGamepadState(0, gp);
        mgr.Tick(0.05f);
        EXPECT_EQ(mgr.GetActiveDevice(), EInputDeviceType::KeyboardMouse);

        // Real gamepad button press sustained >= 2 frames switches cleanly to Xbox
        gp.Buttons[static_cast<size_t>(GamepadButton::A)] = true;
        for (int f = 0; f < 2; ++f) {
            Input::BeginHeadlessFrame();
            Input::InjectGamepadState(0, gp);
            mgr.Tick(0.10f);
        }
        EXPECT_EQ(mgr.GetActiveDevice(), EInputDeviceType::Xbox);

        // Releasing button, then pressing Space switches back to Keyboard & Mouse
        gp.Buttons[static_cast<size_t>(GamepadButton::A)] = false;
        Input::BeginHeadlessFrame();
        Input::InjectGamepadState(0, gp);
        Input::InjectKeyState(KeyCode::Space, true);
        mgr.Tick(0.20f);
        EXPECT_EQ(mgr.GetActiveDevice(), EInputDeviceType::KeyboardMouse);

        // Moving stick meaningfully past threshold after settle switches to PlayStation if DualSense is used
        GamepadState ds{};
        ds.Connected = true;
        ds.Name = "DualSense Wireless Controller";
        ds.Axes[static_cast<size_t>(GamepadAxis::LeftTrigger)] = -1.0f;
        ds.Axes[static_cast<size_t>(GamepadAxis::RightTrigger)] = -1.0f;
        for (int f = 0; f < 4; ++f) {
            Input::BeginHeadlessFrame();
            Input::InjectGamepadState(0, ds);
            mgr.Tick(0.10f);
            EXPECT_EQ(mgr.GetActiveDevice(), EInputDeviceType::KeyboardMouse);
        }

        ds.Axes[static_cast<size_t>(GamepadAxis::LeftX)] = 0.85f;
        for (int f = 0; f < 2; ++f) {
            Input::BeginHeadlessFrame();
            Input::InjectGamepadState(0, ds);
            mgr.Tick(0.10f);
        }
        EXPECT_EQ(mgr.GetActiveDevice(), EInputDeviceType::PlayStation);
    }

    TEST(EngivixUITests, InputGlyph_DynamicActionMappingLookupOverridesDefaultsAndSupportsCustomActions) {
        struct ScopedHeadless : IUIInputProvider {
            bool IsApplicationFocused() const override { return Input::IsApplicationFocused(); }
            bool HasKeyboardMouseActivity() const override { return Input::HasKeyboardMouseActivity(); }
            bool IsGamepadConnected(int slot) const override { return Input::IsGamepadConnected(slot); }
            bool IsGamepadButtonPressed(int slot, int button) const override { return Input::IsGamepadButtonPressed(slot, button); }
            float GetGamepadAxis(int slot, int axis) const override { return Input::GetGamepadAxis(slot, axis); }
            std::string GetGamepadName(int slot) const override { return Input::GetGamepadName(slot); }
            std::vector<KeyCode> GetActionKeys(const std::string& actionName) const override { return Input::GetActionKeys(actionName); }
            std::vector<int> GetActionGamepadButtons(const std::string& actionName) const override { return Input::GetActionGamepadButtons(actionName); }

            ScopedHeadless() {
                Input::SetHeadlessMode(true);
                SetUIInputProvider(this);
                FInputGlyphManager::Get().ResetAutoDetection();
            }
            ~ScopedHeadless() override {
                SetUIInputProvider(nullptr);
                Input::ClearActionMapping("Jump");
                Input::ClearActionMapping("TurboBoost");
                FInputGlyphManager::Get().ResetAutoDetection();
                Input::SetHeadlessMode(false);
            }
        } guard;

        auto& mgr = FInputGlyphManager::Get();

        // 1. Default static lookup works out of the box
        EXPECT_EQ(mgr.GetGlyphForAction("Jump", EInputDeviceType::KeyboardMouse).Label, "SPACE");
        EXPECT_EQ(mgr.GetGlyphForAction("Jump", EInputDeviceType::Xbox).Label, "A");

        // 2. Runtime rebind in Input.cpp dynamically overrides static defaults across all devices
        Input::AddActionMapping("Jump", KeyCode::F);
        Input::AddGamepadActionMapping("Jump", GamepadButton::Y);
        EXPECT_EQ(mgr.GetGlyphForAction("Jump", EInputDeviceType::KeyboardMouse).Label, "F");
        EXPECT_EQ(mgr.GetGlyphForAction("Jump", EInputDeviceType::Xbox).Label, "Y");
        EXPECT_EQ(mgr.GetGlyphForAction("Jump", EInputDeviceType::PlayStation).Label, "△");
        EXPECT_EQ(mgr.GetGlyphForAction("Jump", EInputDeviceType::Nintendo).Label, "X");

        // 3. Clearing dynamic override cleanly restores default mapping
        Input::ClearActionMapping("Jump");
        EXPECT_EQ(mgr.GetGlyphForAction("Jump", EInputDeviceType::KeyboardMouse).Label, "SPACE");
        EXPECT_EQ(mgr.GetGlyphForAction("Jump", EInputDeviceType::Xbox).Label, "A");

        // 4. Custom gameplay action registered only in Input.cpp works directly in SInputGlyph without duplicate FInputGlyphManager registration
        Input::AddActionMapping("TurboBoost", KeyCode::LeftShift);
        Input::AddGamepadActionMapping("TurboBoost", GamepadButton::RightBumper);

        auto glyphWidget = CreateRef<SInputGlyph>();
        glyphWidget->Action("TurboBoost").OverrideDevice(EInputDeviceType::KeyboardMouse);
        EXPECT_EQ(glyphWidget->GetCurrentVisual().Label, "SHIFT");

        glyphWidget->OverrideDevice(EInputDeviceType::Xbox);
        EXPECT_EQ(glyphWidget->GetCurrentVisual().Label, "RB");

        glyphWidget->OverrideDevice(EInputDeviceType::PlayStation);
        EXPECT_EQ(glyphWidget->GetCurrentVisual().Label, "R1");
    }

    TEST(EngivixUITests, SScrollBar_OrientationDragClickAndCursorQuery) {
        // Horizontal scrollbar
        float lastH = -1.0f;
        auto hBar = CreateRef<SScrollBar>(EScrollBarOrientation::Horizontal);
        hBar->onUserScrolled([&](float v) { lastH = v; });
        hBar->setTrackRect({ 40.0f, 190.0f, 200.0f, 10.0f });
        hBar->setState(600.0f, 200.0f, 0.0f);

        EXPECT_TRUE(hBar->isNeeded());
        EXPECT_FLOAT_EQ(hBar->getMaxScroll(), 400.0f);
        EXPECT_EQ(hBar->onCursorQuery(), ECursorType::None);

        // Hover returns Arrow cursor (never IBeam)
        hBar->onMouseEnter(hBar->getGeometry(), FMouseEvent(EKeys::LeftMouseButton, { 100.0f, 195.0f }));
        EXPECT_EQ(hBar->onCursorQuery(), ECursorType::Arrow);

        // Click on far end of track jumps scroll offset toward maxScroll
        auto replyDown = hBar->onMouseButtonDown(hBar->getGeometry(), FMouseEvent(EKeys::LeftMouseButton, { 235.0f, 195.0f }));
        EXPECT_TRUE(replyDown.isHandled);
        EXPECT_TRUE(hBar->isDragging());
        EXPECT_NEAR(lastH, 400.0f, 1.0f);

        // Dragging past left edge clamps cleanly to 0
        hBar->onMouseMove(hBar->getGeometry(), FMouseEvent(EKeys::LeftMouseButton, { -50.0f, 195.0f }));
        EXPECT_FLOAT_EQ(hBar->getScrollOffset(), 0.0f);
        hBar->onMouseButtonUp(hBar->getGeometry(), FMouseEvent(EKeys::LeftMouseButton, { -50.0f, 195.0f }));
        EXPECT_FALSE(hBar->isDragging());

        // Vertical scrollbar hidden when content fits viewport
        auto vBar = CreateRef<SScrollBar>(EScrollBarOrientation::Vertical);
        vBar->setTrackRect({ 390.0f, 0.0f, 10.0f, 200.0f });
        vBar->setState(150.0f, 200.0f, 0.0f);
        EXPECT_FALSE(vBar->isNeeded());
        EXPECT_FLOAT_EQ(vBar->getMaxScroll(), 0.0f);

        // Vertical scrollbar drag works when content overflows
        float lastV = -1.0f;
        vBar->onUserScrolled([&](float v) { lastV = v; });
        vBar->setState(600.0f, 200.0f, 0.0f);
        EXPECT_TRUE(vBar->isNeeded());
        auto vThumb = vBar->computeThumbRect();
        vBar->onMouseButtonDown(vBar->getGeometry(), FMouseEvent(EKeys::LeftMouseButton, { 395.0f, vThumb.y + 4.0f }));
        vBar->onMouseMove(vBar->getGeometry(), FMouseEvent(EKeys::LeftMouseButton, { 395.0f, vThumb.y + 4.0f + 500.0f }));
        EXPECT_FLOAT_EQ(lastV, 400.0f);
        vBar->onMouseButtonUp(vBar->getGeometry(), FMouseEvent(EKeys::LeftMouseButton, { 395.0f, 195.0f }));
        EXPECT_FALSE(vBar->isDragging());
    }

    TEST(EngivixUITests, SSliderField_SyncsSliderAndNumberFieldWithClamping) {
        int notifyCount = 0;
        float lastVal = -1.0f;
        auto field = CreateRef<SSliderField>();
        field->minValue(0.0f).maxValue(10.0f).value(2.5f)
            .onValueChanged([&](float v) {
                ++notifyCount;
                lastVal = v;
            });

        EXPECT_FLOAT_EQ(field->getValue(), 2.5f);
        EXPECT_FLOAT_EQ(field->getSlider()->getValue(), 2.5f);
        EXPECT_FLOAT_EQ(field->getNumberField()->getValue(), 2.5f);
        EXPECT_EQ(notifyCount, 0);

        // Committing via SNumberField syncs back to SSlider and notifies once
        field->getNumberField()->commitValue(7.25f);
        EXPECT_FLOAT_EQ(field->getValue(), 7.25f);
        EXPECT_FLOAT_EQ(field->getSlider()->getValue(), 7.25f);
        EXPECT_FLOAT_EQ(lastVal, 7.25f);
        EXPECT_EQ(notifyCount, 1);

        // Out-of-range values clamp cleanly to [min, max]
        field->getNumberField()->commitValue(99.0f);
        EXPECT_FLOAT_EQ(field->getValue(), 10.0f);
        EXPECT_FLOAT_EQ(field->getSlider()->getValue(), 10.0f);
        EXPECT_FLOAT_EQ(field->getNumberField()->getValue(), 10.0f);
        EXPECT_EQ(notifyCount, 2);
    }

    TEST(EngivixUITests, EventModifiersAndPaintContextMake) {
        FMouseEvent mouseEv;
        EXPECT_FALSE(mouseEv.hasShift());
        EXPECT_FALSE(mouseEv.hasCtrl());
        EXPECT_FALSE(mouseEv.hasAlt());
        EXPECT_FALSE(mouseEv.hasSuper());

        mouseEv.setShift(true);
        mouseEv.setCtrl(true);
        EXPECT_TRUE(mouseEv.hasShift());
        EXPECT_TRUE(mouseEv.hasCtrl());
        EXPECT_FALSE(mouseEv.hasAlt());
        mouseEv.setShift(false);
        EXPECT_FALSE(mouseEv.hasShift());
        EXPECT_TRUE(mouseEv.hasCtrl());

        FScrollEvent scrollEv;
        scrollEv.setAlt(true);
        scrollEv.setSuper(true);
        EXPECT_TRUE(scrollEv.hasAlt());
        EXPECT_TRUE(scrollEv.hasSuper());
        scrollEv.setAlt(false);
        EXPECT_FALSE(scrollEv.hasAlt());

        FKeyEvent keyEv;
        keyEv.setCtrl(true);
        keyEv.setShift(true);
        EXPECT_TRUE(keyEv.hasCtrl());
        EXPECT_TRUE(keyEv.hasShift());
        keyEv.setCtrl(false);
        EXPECT_FALSE(keyEv.hasCtrl());

        struct NullUIRenderer : public IUIRenderer {
            float dpi = 1.5f;
            glm::vec2 vp{1920.0f, 1080.0f};
            void beginFrame(const glm::mat4&) override {}
            void endFrame() override {}
            void shutdown() override {}
            void setGlobalAlpha(float) override {}
            void setRenderLayer(RenderLayer) override {}
            void setViewport(float w, float h) override { vp = {w, h}; }
            glm::vec2 getViewportSize() const override { return vp; }
            void setClearColor(const glm::vec4&) override {}
            int getDrawCallCount() const override { return 0; }
            RenderLayer getRenderLayer() const override { return RenderLayer::Content; }
            void setDPIScale(float s) override { dpi = s; }
            float getDPIScale() const override { return dpi; }
            void clearTextureCache() override {}
            void DrawTree(const Ref<SWidget>&, const Geometry&) override {}
            void beginViewportRenderPass(const glm::vec4&) override {}
            void endViewportRenderPass() override {}
            void InvalidateRegion(const glm::vec4&) override {}
            void ClearDirtyRegions() override {}
            void drawRect(const glm::vec4&, const glm::vec4&) override {}
            void drawGradientRect(const glm::vec4&, const glm::vec4&, const glm::vec4&, EGradientType, const glm::vec4&) override {}
            void drawRotatedRect(const glm::vec2&, const glm::vec2&, float, const glm::vec4&, float) override {}
            void drawRoundedRect(const glm::vec4&, const glm::vec4&, float, int) override {}
            void drawRoundedRectStroke(const glm::vec4&, const glm::vec4&, float, float, int) override {}
            void drawTexturedRoundedRect(const glm::vec4&, const glm::vec4&, TextureHandle, const glm::vec4&, float, int) override {}
            void drawTexturedRect(const glm::vec4&, const glm::vec4&, TextureHandle, const glm::vec4&, bool) override {}
            void drawSDFText(const glm::vec4&, const glm::vec4&, TextureHandle, const glm::vec4&, const FTextEffectsBase&) override {}
            void drawAnnulusSector(const glm::vec2&, float, float, float, float, const glm::vec4&, int) override {}
            void drawTriangle(const glm::vec2&, const glm::vec2&, const glm::vec2&, const glm::vec4&) override {}
            void drawIcon(const glm::vec4&, const std::string&, const glm::vec4&) override {}
            void drawBlurredRect(const glm::vec4&, const glm::vec4&, float, float) override {}
            void drawShape(const glm::vec4&, const CornerSpec&, const glm::vec4&) override {}
            void drawTexturedShape(const glm::vec4&, const glm::vec4&, TextureHandle, const CornerSpec&, const glm::vec4&) override {}
            void drawShapeOutline(const glm::vec4&, const CornerSpec&, const glm::vec4&, float, int) override {}
            void drawAdvancedRect(const glm::vec4&, const FAdvancedRectEffects&) override {}
            void pushClipRect(const glm::vec4&) override {}
            void pushClipShape(const glm::vec4&, const CornerSpec&) override {}
            void popClipRect() override {}
            glm::vec4 getCurrentClipRect() const override { return {-1, -1, -1, -1}; }
            void resetClipping() override {}
        };
        NullUIRenderer renderer;
        Geometry geo;
        PaintContext ctx = PaintContext::make(renderer, geo);
        EXPECT_FLOAT_EQ(ctx.dpiScale, 1.5f);
        EXPECT_FLOAT_EQ(ctx.viewportSize.x, 1920.0f);
        EXPECT_FLOAT_EQ(ctx.viewportSize.y, 1080.0f);
    }

    TEST(EngivixUITests, DataWidgets_CompileAndBasicLayout) {
        std::vector<int> items = { 1, 2, 3, 4, 5 };

        auto vlist = CreateRef<SVirtualizedList<int>>();
        vlist->setData(&items);
        EXPECT_EQ(vlist->getItemCount(), 5u);

        auto pooled = CreateRef<SVirtualList<int>>();
        pooled->data(items);
        pooled->itemHeight(28.0f);
        pooled->refresh();

        auto timeline = CreateRef<STimeline>();
        EXPECT_NE(timeline, nullptr);
    }

}
