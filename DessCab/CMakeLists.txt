cmake_minimum_required(VERSION 3.24)
project(DessCab VERSION 0.3.0 LANGUAGES CXX OBJCXX)
if(NOT APPLE)
  message(FATAL_ERROR "This target builds on macOS with the Apple SDK.")
endif()
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
  message(FATAL_ERROR "Use a separate build directory.")
endif()
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_OBJCXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_OBJCXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
set(AUSDK "" CACHE PATH "Apple AudioUnitSDK 1.4.0 checkout")
set(VSTSDK "" CACHE PATH "Optional Steinberg VST3 SDK 3.8 checkout")
set(DC_PYTHON "/usr/bin/python3" CACHE FILEPATH "Python with NumPy")
set(FRAMEWORKS "-framework AppKit" "-framework Foundation" "-framework AudioToolbox"
    "-framework AudioUnit" "-framework CoreAudio" "-framework Accelerate" "-framework QuartzCore")
add_compile_options("$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>")
if(NOT EXISTS "${AUSDK}/LICENSE.txt" OR NOT EXISTS "${AUSDK}/include/AudioUnitSDK/AUBase.h")
  message(FATAL_ERROR "Set AUSDK to a separate AudioUnitSDK source directory")
endif()
file(GLOB apple_cpp "${AUSDK}/src/AudioUnitSDK/*.cpp")
add_library(appleau STATIC ${apple_cpp})
target_include_directories(appleau SYSTEM PUBLIC "${AUSDK}/include")

if(VSTSDK)
  if(NOT EXISTS "${VSTSDK}/LICENSE.txt")
    message(FATAL_ERROR "Missing VST SDK license")
  endif()
  file(GLOB vi "${VSTSDK}/pluginterfaces/base/*.cpp")
  set(vsources ${vi})
  foreach(f base/source/baseiids base/source/fbuffer base/source/fdebug base/source/fobject
       base/source/fstreamer base/source/fstring base/source/updatehandler base/thread/source/flock
       public.sdk/source/common/commoniids public.sdk/source/common/commonstringconvert
       public.sdk/source/common/memorystream public.sdk/source/common/pluginview
       public.sdk/source/main/pluginfactory public.sdk/source/main/moduleinit
       public.sdk/source/vst/vstaudioeffect public.sdk/source/vst/vstbus
       public.sdk/source/vst/vstcomponentbase public.sdk/source/vst/vstcomponent
       public.sdk/source/vst/vsteditcontroller public.sdk/source/vst/vstinitiids
       public.sdk/source/vst/vstparameters public.sdk/source/vst/utility/stringconvert
       public.sdk/source/vst/hosting/parameterchanges public.sdk/source/vst/hosting/hostclasses
       public.sdk/source/vst/hosting/pluginterfacesupport)
    list(APPEND vsources "${VSTSDK}/${f}.cpp")
  endforeach()
  add_library(steinberg STATIC ${vsources})
  target_include_directories(steinberg SYSTEM PUBLIC "${VSTSDK}")
  target_compile_definitions(steinberg PUBLIC RELEASE=1)
endif()
add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/Design.h"
  COMMAND "${CMAKE_COMMAND}" -E env PYTHONDONTWRITEBYTECODE=1 OPENBLAS_NUM_THREADS=1
     VECLIB_MAXIMUM_THREADS=1 "${DC_PYTHON}" "${CMAKE_SOURCE_DIR}/tools/synthesize.py"
     --header "${CMAKE_BINARY_DIR}/Design.h"
  DEPENDS tools/synthesize.py tools/drivers.py tools/radiation.py VERBATIM)
add_custom_target(designs DEPENDS "${CMAKE_BINARY_DIR}/Design.h")
add_library(cab INTERFACE)
add_dependencies(cab designs)
target_include_directories(cab INTERFACE "${CMAKE_SOURCE_DIR}/player" "${CMAKE_BINARY_DIR}" "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(cab INTERFACE ${FRAMEWORKS})
add_executable(core tests/core.cpp)
target_link_libraries(core PRIVATE cab)
function(stage target kind license)
  set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${CMAKE_SOURCE_DIR}/tools/stage.py")
  add_custom_command(TARGET ${target} POST_BUILD
    COMMAND "${DC_PYTHON}" "${CMAKE_SOURCE_DIR}/tools/stage.py" ${kind}
            "$<TARGET_FILE:${target}>" "${CMAKE_BINARY_DIR}/stage" "${license}" VERBATIM)
endfunction()
add_library(dcau MODULE src/AudioUnit.mm src/AUView.mm src/Editor.mm)
target_link_libraries(dcau PRIVATE cab appleau)
target_link_options(dcau PRIVATE "-Wl,-dead_strip" "-Wl,-exported_symbol,_DessCabFactory")
stage(dcau component "${AUSDK}/LICENSE.txt")
add_executable(testau tests/TestAU.mm)
target_link_libraries(testau PRIVATE cab)
target_compile_definitions(dcau PRIVATE DC_EDITOR=1 DC_AU=1)
add_executable(editorau tests/EditorAU.mm)
target_link_libraries(editorau PRIVATE cab)
if(VSTSDK)
  add_library(dcvst MODULE src/VST3.mm src/Editor.mm "${VSTSDK}/public.sdk/source/main/macmain.cpp")
  target_link_libraries(dcvst PRIVATE cab steinberg)
  target_link_options(dcvst PRIVATE "-Wl,-dead_strip" "-Wl,-exported_symbol,_bundleEntry"
      "-Wl,-exported_symbol,_bundleExit" "-Wl,-exported_symbol,_GetPluginFactory")
  stage(dcvst vst3 "${VSTSDK}/LICENSE.txt")
endif()
if(VSTSDK)
  add_executable(testvst tests/TestVST.mm)
  target_link_libraries(testvst PRIVATE cab steinberg)
endif()
add_executable(listenhost player/Listen.mm)
target_link_libraries(listenhost PRIVATE cab "-framework UniformTypeIdentifiers")
add_executable(realtime tests/Realtime.mm)
target_link_libraries(realtime PRIVATE cab)
add_executable(portable tests/Portable.cpp)
set_target_properties(portable PROPERTIES CXX_STANDARD 17)
target_include_directories(portable PRIVATE src)
add_executable(bank tests/Bank.cpp)
set_target_properties(bank PROPERTIES CXX_STANDARD 17)
add_dependencies(bank designs)
target_include_directories(bank PRIVATE src "${CMAKE_BINARY_DIR}")
add_executable(icon tools/Icon.mm)
target_link_libraries(icon PRIVATE "-framework AppKit")
add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/DessCab.icns"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_BINARY_DIR}/DessCab.iconset"
  COMMAND "$<TARGET_FILE:icon>" "${CMAKE_BINARY_DIR}/DessCab.iconset"
  COMMAND iconutil --convert icns -o "${CMAKE_BINARY_DIR}/DessCab.icns" "${CMAKE_BINARY_DIR}/DessCab.iconset"
  DEPENDS icon VERBATIM)
add_custom_target(art DEPENDS "${CMAKE_BINARY_DIR}/DessCab.icns")
add_dependencies(listenhost art)
