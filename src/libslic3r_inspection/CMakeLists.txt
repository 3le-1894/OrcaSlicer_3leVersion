cmake_minimum_required(VERSION 3.13)

get_filename_component(_inspection_src "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(_inspection_gui "${_inspection_src}/slic3r/GUI")
add_library(libslic3r_inspection STATIC
    ${_inspection_gui}/CommandCatalog.cpp
    ${_inspection_gui}/Mcp/McpArguments.cpp
    ${_inspection_gui}/Mcp/McpProtocol.cpp
    ${_inspection_gui}/Mcp/McpHttpServer.cpp
    ${_inspection_gui}/Mcp/McpToken.cpp
    ${_inspection_gui}/Mcp/InspectionCore.cpp
    ${_inspection_gui}/Mcp/ProcessActionCore.cpp
    ${_inspection_gui}/Mcp/PlateActionCore.cpp
    ${_inspection_gui}/Mcp/SliceActionCore.cpp
    ${_inspection_gui}/Mcp/SliceOwner.cpp
    ${_inspection_gui}/Mcp/ExportActionCore.cpp
    ${_inspection_gui}/Mcp/ExportFiles.cpp
)
find_package(Threads REQUIRED)
target_compile_features(libslic3r_inspection PUBLIC cxx_std_17)
target_include_directories(libslic3r_inspection PUBLIC "${_inspection_src}" "${_inspection_src}/../deps_src")
target_link_libraries(libslic3r_inspection PUBLIC boost_libs nlohmann_json Threads::Threads miniz OpenSSL::Crypto)
if(WIN32)
    target_link_libraries(libslic3r_inspection PRIVATE ws2_32)
endif()
