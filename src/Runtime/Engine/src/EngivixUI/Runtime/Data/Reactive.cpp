#include "Reactive.h"
#include <map>
#include <vector>

namespace Engivix::UI {

struct FReactiveContext {
    int batchCount = 0;
    std::map<void*, std::function<void()>> dirtyList;
    std::vector<std::function<void(IReactiveState*)>> accessObservers;
};

static thread_local FReactiveContext GContext;

void FReactiveBatch::Begin() {
    GContext.batchCount++;
}

void FReactiveBatch::End() {
    if (GContext.batchCount <= 0) {
        GContext.batchCount = 0;
        return;
    }
    if (--GContext.batchCount == 0) {
        // Notifications can trigger more changes, so we loop until stable (capped to prevent cyclic hangs)
        constexpr int kMaxBatchIterations = 64;
        int iterations = 0;
        while (!GContext.dirtyList.empty() && iterations < kMaxBatchIterations) {
            ++iterations;
            auto dirty = std::move(GContext.dirtyList);
            GContext.dirtyList.clear();
            for (auto& pair : dirty) {
                if (pair.second) {
                    pair.second();
                }
            }
        }
        GContext.dirtyList.clear();
    }
}

bool FReactiveBatch::IsBatching() {
    return GContext.batchCount > 0;
}

void FReactiveBatch::Defer(void* key, std::function<void()> notifyFunc) {
    GContext.dirtyList[key] = std::move(notifyFunc);
}

void FReactiveBatch::RecordAccess(IReactiveState* state) {
    if (!GContext.accessObservers.empty()) {
        GContext.accessObservers.back()(state);
    }
}

// Internal helpers for dependency tracking
void PushReactiveObserver(std::function<void(IReactiveState*)> observer) {
    GContext.accessObservers.push_back(std::move(observer));
}

void PopReactiveObserver() {
    if (!GContext.accessObservers.empty()) {
        GContext.accessObservers.pop_back();
    }
}

} // namespace Engivix::UI
