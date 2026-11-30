# Events target (Interface library)
project(Engivix.Events)

add_library(Engivix.Events INTERFACE)

target_include_directories(Engivix.Events INTERFACE
    include
)

# Depends on Engivix.Foundation
target_link_libraries(Engivix.Events INTERFACE
    Engivix.Foundation
    EnTT::EnTT
)
