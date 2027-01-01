# Definitive Edition: rigid bodies for the picture, computed by Jolt Physics in a thread of its own. Knows nothing of the game; the game knows nothing of Jolt.

add_library(core_definitive_physics STATIC
    Include/Definitive/Physics/Breaker.h
    Include/Definitive/Physics/PhysicsWorld.h
    Include/Definitive/Physics/Ride.h
    Source/Breaker.cpp
    Source/PhysicsWorld.cpp
    Source/Ride.cpp
)

set_property(TARGET core_definitive_physics PROPERTY CXX_STANDARD 20)

target_include_directories(core_definitive_physics PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/Include
)

target_link_libraries(core_definitive_physics PRIVATE jolt)
