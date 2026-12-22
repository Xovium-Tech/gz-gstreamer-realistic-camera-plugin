cmake_minimum_required(VERSION 3.16)
project(GstRealisticCameraSystem VERSION 0.4.0 LANGUAGES CXX)

include(GNUInstallDirs)
# Release archives omit developer tests but build with the same default command.
set(GST_PLANE_CAMERA_TESTING_DEFAULT OFF)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/core/CMakeLists.txt")
  set(GST_PLANE_CAMERA_TESTING_DEFAULT ON)
endif()
option(BUILD_TESTING "Build the testing tree." ${GST_PLANE_CAMERA_TESTING_DEFAULT})
include(CTest)
include(cmake/GazeboBackend.cmake)
gst_plane_camera_validate_backend()

option(GST_PLANE_CAMERA_BUILD_PLUGIN "Build the selected Gazebo adapter" ON)
option(GST_PLANE_CAMERA_RUNTIME_TESTS "Enable rendering-dependent simulator smoke tests" OFF)
option(XOVIUM_EFFECTS_ONLY "Build the portable camera effects without Gazebo or GStreamer" OFF)

find_package(OpenCV 4 REQUIRED COMPONENTS core imgproc)
add_library(gst_plane_camera_effects STATIC
  src/core/CameraEffects.cc
  src/core/WetLens.cc
  src/core/StreamConfig.cc)
target_compile_features(gst_plane_camera_effects PUBLIC cxx_std_17)
target_include_directories(gst_plane_camera_effects PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_link_libraries(gst_plane_camera_effects PRIVATE opencv_core opencv_imgproc)
set_target_properties(gst_plane_camera_effects PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(xovium_camera SHARED src/adapters/offline/Camera.cc)
target_include_directories(xovium_camera PRIVATE src/core)
target_link_libraries(xovium_camera PRIVATE gst_plane_camera_effects opencv_core)
if(BUILD_TESTING)
  add_executable(offline_camera_tests tests/core/OfflineCameraTests.cc)
  target_include_directories(offline_camera_tests PRIVATE src/core)
  target_link_libraries(offline_camera_tests PRIVATE xovium_camera gst_plane_camera_effects opencv_core)
  add_test(NAME offline_camera COMMAND offline_camera_tests)
endif()
if(XOVIUM_EFFECTS_ONLY)
  install(TARGETS xovium_camera LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}")
  install(FILES include/xovium/camera.h DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/xovium")
  return()
endif()

find_package(PkgConfig REQUIRED)
find_package(Threads REQUIRED)
pkg_check_modules(GSTREAMER REQUIRED IMPORTED_TARGET
  gstreamer-1.0 gstreamer-app-1.0 gstreamer-video-1.0)

# The streaming implementation has no Gazebo headers or link dependencies.
# PIC permits this static core to be linked into the shared Gazebo plugin.
add_library(gst_plane_camera_core STATIC
  src/core/RgbRecorder.cc
  src/core/StreamPipeline.cc)
target_compile_features(gst_plane_camera_core PUBLIC cxx_std_17)
target_include_directories(gst_plane_camera_core PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_link_libraries(gst_plane_camera_core PUBLIC
  PkgConfig::GSTREAMER Threads::Threads gst_plane_camera_effects PRIVATE opencv_core opencv_imgproc)
set_target_properties(gst_plane_camera_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(GST_PLANE_CAMERA_BUILD_PLUGIN)
  add_library(GstRealisticCameraSystem SHARED
    src/adapters/gzsim/GstRealisticCameraSystem.cc)
  target_link_libraries(GstRealisticCameraSystem PRIVATE gst_plane_camera_core)
  gst_plane_camera_configure_backend(GstRealisticCameraSystem)
  set_target_properties(GstRealisticCameraSystem PROPERTIES
    OUTPUT_NAME GstRealisticCameraSystem POSITION_INDEPENDENT_CODE ON)

  set(GST_PLANE_CAMERA_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}" CACHE PATH
    "Install directory for libGstRealisticCameraSystem.so")
  install(TARGETS GstRealisticCameraSystem
    LIBRARY DESTINATION "${GST_PLANE_CAMERA_INSTALL_DIR}")
endif()

if(BUILD_TESTING)
  add_subdirectory(tests/core)
  add_test(NAME cmake.backend_selection
    COMMAND "${CMAKE_COMMAND}"
      "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
      "-DTEST_BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}/backend-selection-test"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/BackendSelection.cmake")

  if(GST_PLANE_CAMERA_BUILD_PLUGIN AND UNIX)
    add_test(NAME plugin.linkage
      COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/smoke/check_linkage.sh"
        "${GZ_DISTRO}" "$<TARGET_FILE:GstRealisticCameraSystem>")
    if(GST_PLANE_CAMERA_RUNTIME_TESTS)
      add_test(NAME plugin.runtime
        COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/smoke/run.sh"
          "${GZ_DISTRO}" "$<TARGET_FILE_DIR:GstRealisticCameraSystem>")
      set_tests_properties(plugin.runtime PROPERTIES
        SKIP_RETURN_CODE 77 TIMEOUT 90 LABELS "runtime")
    endif()
  endif()
endif()
