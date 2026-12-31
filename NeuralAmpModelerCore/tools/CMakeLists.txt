file(GLOB_RECURSE NAM_SOURCES CONFIGURE_DEPENDS ../NAM/*.cpp ../NAM/*.c ../NAM/*.h)

set(TOOLS benchmodel loadmodel loadmodel_manifest render_model)

add_custom_target(tools ALL
	DEPENDS ${TOOLS})

include_directories(.. ${NAM_DEPS_PATH}/eigen ${NAM_DEPS_PATH}/nlohmann)

# Compile Core once as OBJECTs so static model factory self-registrations are
# always linked into every tool executable without repeating every TU 4x.
add_library(nam_core_tools OBJECT ${NAM_SOURCES})
target_compile_features(nam_core_tools PUBLIC cxx_std_17)
set_target_properties(nam_core_tools PROPERTIES CXX_VISIBILITY_PRESET hidden)

add_executable(loadmodel loadmodel.cpp $<TARGET_OBJECTS:nam_core_tools>)
add_executable(loadmodel_manifest loadmodel_manifest.cpp $<TARGET_OBJECTS:nam_core_tools>)
add_executable(render_model render_model.cpp ../../AudioDSPTools/dsp/wav.cpp $<TARGET_OBJECTS:nam_core_tools>)
add_executable(benchmodel benchmodel.cpp $<TARGET_OBJECTS:nam_core_tools>)

# run_tests compiles NAM_SOURCES without optimizations (-O0 / /Od) and with
# assertions enabled (-UNDEBUG / /UNDEBUG) so allocation tracking stays exact.
add_executable(run_tests run_tests.cpp test/allocation_tracking.cpp ${NAM_SOURCES})
target_compile_features(run_tests PRIVATE cxx_std_17)
if (MSVC)
	target_compile_options(run_tests PRIVATE /Od /UNDEBUG)
else()
	target_compile_options(run_tests PRIVATE -O0)
	target_compile_options(run_tests PRIVATE
		$<$<OR:$<CONFIG:Release>,$<CONFIG:RelWithDebInfo>,$<CONFIG:MinSizeRel>>:-UNDEBUG>
	)
endif()

# Option to enable ADDASSERT test (tests that assertions are actually enabled)
option(ENABLE_ASSERT_TEST "Enable ADDASSERT test to verify assertions are enabled" OFF)
if(ENABLE_ASSERT_TEST)
	target_compile_definitions(run_tests PRIVATE ADDASSERT)
endif()

source_group(NAM ${CMAKE_CURRENT_SOURCE_DIR} FILES ${NAM_SOURCES})

foreach(TOOL_TARGET IN LISTS TOOLS)
	target_compile_features(${TOOL_TARGET} PUBLIC cxx_std_17)
endforeach()

set_target_properties(${TOOLS}
	PROPERTIES
	CXX_VISIBILITY_PRESET hidden
	INTERPROCEDURAL_OPTIMIZATION TRUE
	PREFIX ""
)

if (CMAKE_SYSTEM_NAME STREQUAL "Windows")
	target_compile_definitions(nam_core_tools PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
	foreach(TOOL_TARGET IN LISTS TOOLS)
		target_compile_definitions(${TOOL_TARGET} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
	endforeach()
endif()

if (MSVC)
	target_compile_options(nam_core_tools PRIVATE
		"$<$<CONFIG:DEBUG>:/W4>"
		"$<$<CONFIG:RELEASE>:/O2>"
	)
	foreach(TOOL_TARGET IN LISTS TOOLS)
		target_compile_options(${TOOL_TARGET} PRIVATE
			"$<$<CONFIG:DEBUG>:/W4>"
			"$<$<CONFIG:RELEASE>:/O2>"
		)
	endforeach()
else()
	target_compile_options(nam_core_tools PRIVATE
		-Wall -Wextra -Wpedantic -Wstrict-aliasing -Wunreachable-code -Weffc++ -Wno-unused-parameter
		"$<$<CONFIG:DEBUG>:-Og;-ggdb;-Werror>"
		# Keep IEEE NaN/Inf behavior for model validation and JSON parsing.
		"$<$<CONFIG:RELEASE>:-O3>"
	)
	foreach(TOOL_TARGET IN LISTS TOOLS)
		target_compile_options(${TOOL_TARGET} PRIVATE
			-Wall -Wextra -Wpedantic -Wstrict-aliasing -Wunreachable-code -Weffc++ -Wno-unused-parameter
			"$<$<CONFIG:DEBUG>:-Og;-ggdb;-Werror>"
			# Keep IEEE NaN/Inf behavior for model validation and JSON parsing.
			"$<$<CONFIG:RELEASE>:-O3>"
		)
	endforeach()
endif()

# There's an error in eigen's
# Dependencies/eigen/Eigen/src/Core/products/GeneralBlockPanelKernel.h
# Don't let this break my build on debug:
set_source_files_properties(../NAM/dsp.cpp PROPERTIES COMPILE_FLAGS "-Wno-error")
set_source_files_properties(../NAM/conv1d.cpp PROPERTIES COMPILE_FLAGS "-Wno-error")
