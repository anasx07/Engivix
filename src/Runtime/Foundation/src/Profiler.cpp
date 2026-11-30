#include "Engivix/Core/Profiler.h"

namespace Engivix {

    Instrumentor& Instrumentor::Get() {
        static Instrumentor instance;
        return instance;
    }

} // namespace Engivix
