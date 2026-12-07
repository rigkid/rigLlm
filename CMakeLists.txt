file(READ "${CMAKE_CURRENT_LIST_DIR}/pack.json" PACK_JSON)
string(JSON PACK_NAME GET "${PACK_JSON}" name)

foreach(_dep IN ITEMS rigLlmComponent rigAssetLib rigAcp)
	if(NOT TARGET ${_dep})
		if(DEFINED RIGKIT_ROOT AND NOT RIGKIT_ROOT STREQUAL "")
			set(_dep_dir "${RIGKIT_ROOT}/packs/${_dep}")
		else()
			set(_dep_dir "${CMAKE_SOURCE_DIR}/packs/${_dep}")
		endif()
		if(EXISTS "${_dep_dir}/CMakeLists.txt")
			add_subdirectory("${_dep_dir}" "${CMAKE_BINARY_DIR}/packs/${_dep}")
		else()
			message(FATAL_ERROR "${PACK_NAME} requires ${_dep} under packs/${_dep}")
		endif()
	endif()
endforeach()

add_library(${PACK_NAME} STATIC
	src/rigLlm.cpp
	src/rigLlm.h
	src/LlmPrefs.h
	src/ILlmBackend.h
	src/LlmHttp.cpp
	src/LlmHttp.h
	src/LlmClient.cpp
	src/LlmClient.h
	src/LlmChat.cpp
	src/LlmChat.h
	src/LlmEcsTools.cpp
	src/LlmEcsTools.h
	src/LlmCodecs.cpp
	src/LlmCodecs.h
	src/LlmModels.cpp
	src/LlmModels.h
	src/LlmWorkspaceTools.cpp
	src/LlmWorkspaceTools.h
)
target_link_libraries(${PACK_NAME} PUBLIC rigkit rigLlmComponent rigAssetLib rigAcp)
if(WIN32)
	target_link_libraries(${PACK_NAME} PUBLIC ws2_32)
endif()
target_include_directories(${PACK_NAME} PUBLIC
	$<BUILD_INTERFACE:${CMAKE_CURRENT_LIST_DIR}/src>
)
target_compile_definitions(${PACK_NAME} PUBLIC RIGKIT_HAS_RIGLLM=1)
message(STATUS "Configured pack: ${PACK_NAME} (LLM trunk, headless)")
