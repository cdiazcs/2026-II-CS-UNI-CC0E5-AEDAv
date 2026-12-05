# Visor VTK opcional (make vtk / make vtk-test); make test y make run no lo necesitan.
cmake_minimum_required(VERSION 3.20)
project(AEDAv LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(AEDAV_WITH_VTK "Construir el visor y las pruebas con VTK" ON)
include(CTest)
find_package(Threads REQUIRED)

# Comparte las demos y el Studio entre el programa y la prueba.
add_library(aedav_astar_playback STATIC astar_playback.cpp)
add_library(aedav_rtree_playback STATIC rtree_playback.cpp)
target_link_libraries(aedav_rtree_playback PUBLIC Threads::Threads)
target_link_libraries(aedav_astar_playback PUBLIC Threads::Threads)
add_library(aedav_demo_support STATIC
    ../demos.cpp ../demos/studio/studio.cpp ../demos/studio/studio_views.cpp
    ../demos/studio/studio_files.cpp ../demos/studio/studio_containers.cpp ../demos/studio/studio_bplus.cpp
    ../demos/studio/studio_concurrency.cpp ../demos/studio/studio_bplus_concurrency.cpp
    ../demos/studio/studio_bplus_panels.cpp ../demos/studio/studio_bplus_docs.cpp
    ../demos/studio/studio_graph.cpp ../demos/studio/studio_graph_concurrency.cpp ../demos/studio/studio_graph_panels.cpp
    ../demos/studio/studio_astar.cpp ../demos/studio/studio_astar_benchmark.cpp
    ../demos/studio/studio_rtree.cpp ../demos/studio/studio_rtree_benchmark.cpp)
target_link_libraries(aedav_demo_support PUBLIC Threads::Threads aedav_astar_playback aedav_rtree_playback)
add_executable(aedav_demos ../main.cpp)
target_link_libraries(aedav_demos PRIVATE aedav_demo_support)
if(BUILD_TESTING)
    add_executable(studio_test ../tests/studio_test.cpp)
    target_link_libraries(studio_test PRIVATE aedav_demo_support)
    add_test(NAME studio_test COMMAND studio_test)
    add_executable(rtree_trace_test ../tests/rtree_trace_test.cpp)
    target_link_libraries(rtree_trace_test PRIVATE aedav_rtree_playback)
    add_test(NAME rtree_trace_test COMMAND rtree_trace_test)
    add_executable(astar_trace_test ../tests/astar_trace_test.cpp)
    target_link_libraries(astar_trace_test PRIVATE aedav_astar_playback)
    add_test(NAME astar_trace_test COMMAND astar_trace_test)
    add_executable(studio_concurrency_test ../tests/studio_concurrency_test.cpp)
    target_link_libraries(studio_concurrency_test PRIVATE aedav_demo_support)
    add_test(NAME studio_concurrency_test COMMAND studio_concurrency_test)
    add_executable(studio_graph_concurrency_test ../tests/studio_graph_concurrency_test.cpp)
    target_link_libraries(studio_graph_concurrency_test PRIVATE aedav_demo_support)
    add_test(NAME studio_graph_concurrency_test COMMAND studio_graph_concurrency_test)
endif()

if(NOT AEDAV_WITH_VTK)
    return()
endif()

find_package(VTK 9.5 REQUIRED COMPONENTS
    CommonCore CommonDataModel ImagingCore IOImage InteractionStyle
    RenderingCore RenderingFreeType RenderingOpenGL2)
if(NOT VTK_FOUND)
    return()
endif()

add_library(aedav_vtk_scene STATIC
    graph_vtk_adapter.cpp graph_vtk_renderer.cpp rtree_vtk_adapter.cpp vtk_scene.cpp viewer.cpp astar_vtk_playback.cpp rtree_vtk_playback.cpp)
target_compile_definitions(aedav_vtk_scene PUBLIC AEDAV_WITH_VTK)
target_link_libraries(aedav_vtk_scene PUBLIC ${VTK_LIBRARIES} aedav_astar_playback aedav_rtree_playback)
target_link_libraries(aedav_demo_support PUBLIC aedav_vtk_scene)

add_executable(aedav_vtk main.cpp)
target_link_libraries(aedav_vtk PRIVATE aedav_vtk_scene)
vtk_module_autoinit(TARGETS aedav_vtk aedav_vtk_scene aedav_demos aedav_demo_support MODULES ${VTK_LIBRARIES})

option(AEDAV_VTK_RENDER_TESTS "Ejecutar pruebas que requieren un contexto OpenGL" OFF)
if(BUILD_TESTING)
    vtk_module_autoinit(TARGETS studio_test MODULES ${VTK_LIBRARIES})
    foreach(name graph_vtk_test rtree_vtk_test rtree_scene_test)
        add_executable(${name} ../tests/${name}.cpp)
        target_link_libraries(${name} PRIVATE aedav_vtk_scene)
        vtk_module_autoinit(TARGETS ${name} MODULES ${VTK_LIBRARIES})
        add_test(NAME ${name} COMMAND ${name})
    endforeach()
    if(AEDAV_VTK_RENDER_TESTS)
        foreach(name astar_trace_vtk_test rtree_trace_vtk_test)
            add_executable(${name} ../tests/${name}.cpp)
            target_link_libraries(${name} PRIVATE aedav_vtk_scene)
            vtk_module_autoinit(TARGETS ${name} MODULES ${VTK_LIBRARIES})
            add_test(NAME ${name} COMMAND ${name})
            set_tests_properties(${name} PROPERTIES TIMEOUT 60)
        endforeach()
        foreach(scene graph astar rtree)
            add_test(NAME ${scene}_vtk_render COMMAND aedav_vtk --${scene} --png
                     ${CMAKE_CURRENT_BINARY_DIR}/${scene}.png)
            set_tests_properties(${scene}_vtk_render PROPERTIES TIMEOUT 30)
        endforeach()
    endif()
endif()
