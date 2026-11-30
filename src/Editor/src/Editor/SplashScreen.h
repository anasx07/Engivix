#pragma once

#include "Engivix/Core.h"

#include <string>

namespace Engivix {

    class ENG_EDITOR_CORE_API SplashScreen {
    public:
        static void Show();
        static void Update(float progress, const std::string& statusText);
        static void Close();
        static void RenderFrame();

    private:
        static void SplashThreadFunc();
    };

}
