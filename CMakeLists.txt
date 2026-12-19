# =============================================================================
# SilverTester —— 测试编排平台（构建脚本）
# -----------------------------------------------------------------------------
# 定位：与被测层零耦合，只做「发现测试包 → 拉起进程 → 收敛结果」。
# 依赖：Windows API 与 nlohmann/json（源码副本，位于 external/Json）。
# 产物：SilverTester.exe（落在本工程根目录）
# 用法：
#     cmake --preset x64-Debug
#     cmake --build --preset build-Debug
# =============================================================================
cmake_minimum_required(VERSION 3.24)

if(MSVC)
    add_compile_options(/WX-)
endif()

project(SilverTester LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

get_filename_component(SILVERTESTER_ROOT "${CMAKE_CURRENT_SOURCE_DIR}" ABSOLUTE)

# -----------------------------------------------------------------------------
# 链接响应文件 BOM 包装：Ninja 写出的 *.rsp 无 BOM，link.exe 按 ANSI 解读中文对象名
# -----------------------------------------------------------------------------
if(MSVC AND CMAKE_GENERATOR MATCHES "Ninja" AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.21)
    set(_wrapper "${SILVERTESTER_ROOT}/cmake/link_rsp_bom.ps1")
    find_program(_powershell NAMES powershell powershell.exe)
    if(EXISTS "${_wrapper}" AND _powershell)
        set(CMAKE_CXX_LINKER_LAUNCHER
            "${_powershell};-NoProfile;-ExecutionPolicy;Bypass;-File;${_wrapper}")
        message(STATUS "链接响应文件 BOM 包装器已启用")
    else()
        message(WARNING "未找到链接包装器或 PowerShell，中文对象名的链接可能报 LNK1104")
    endif()
endif()

# -----------------------------------------------------------------------------
# Vulkan SDK（窗口/呈现所需）
# -----------------------------------------------------------------------------
include("${SILVERTESTER_ROOT}/cmake/VulkanSDK探测.cmake")

# -----------------------------------------------------------------------------
# SDL3（与本工程自建宿主配套，源码副本就地编译）
# -----------------------------------------------------------------------------
include("${SILVERTESTER_ROOT}/cmake/SDL3源文件列表.cmake")
set(SDL3_SOURCES "")
foreach(_sdl_src IN LISTS BYJY_SDL3_SOURCES)
    list(APPEND SDL3_SOURCES "${SILVERTESTER_ROOT}/${_sdl_src}")
endforeach()

add_library(SDL3 STATIC ${SDL3_SOURCES})
target_include_directories(SDL3
    PUBLIC
        "${SILVERTESTER_ROOT}/external/SDL3/include"
        "${SILVERTESTER_ROOT}/external/SDL3/include/build_config"
    PRIVATE
        "${SILVERTESTER_ROOT}/external/SDL3"
        "${SILVERTESTER_ROOT}/external/SDL3/src"
)
target_compile_definitions(SDL3 PUBLIC SDL_STATIC)
target_compile_definitions(SDL3 PRIVATE _CRT_SECURE_NO_WARNINGS SDL_MAIN_HANDLED)
if(MSVC)
    target_compile_options(SDL3 PRIVATE /utf-8 /MP)
endif()
target_link_libraries(SDL3 PUBLIC
    user32 gdi32 shell32 setupapi winmm imm32 version ole32 oleaut32 advapi32 uuid)

# -----------------------------------------------------------------------------
# Dear ImGui（核心 + SDL3/Vulkan 后端）
# -----------------------------------------------------------------------------
set(IMGUI_ROOT "${SILVERTESTER_ROOT}/external/Dear_ImGui")
add_library(ImGui STATIC
    "${IMGUI_ROOT}/imgui/imgui.cpp"
    "${IMGUI_ROOT}/imgui/imgui_draw.cpp"
    "${IMGUI_ROOT}/imgui/imgui_tables.cpp"
    "${IMGUI_ROOT}/imgui/imgui_widgets.cpp"
    "${IMGUI_ROOT}/backends/imgui_impl_sdl3.cpp"
    "${IMGUI_ROOT}/backends/imgui_impl_vulkan.cpp"
)
target_include_directories(ImGui PUBLIC
    "${IMGUI_ROOT}"
    "${IMGUI_ROOT}/imgui"
    "${IMGUI_ROOT}/backends"
    "${BYJY_VULKAN_INCLUDE_DIR}"
)
target_compile_definitions(ImGui PRIVATE _CRT_SECURE_NO_WARNINGS SDL_MAIN_HANDLED)
if(MSVC)
    target_compile_options(ImGui PRIVATE /utf-8 /MP)
endif()
target_link_libraries(ImGui PUBLIC SDL3 "${BYJY_VULKAN_LIB}")

# -----------------------------------------------------------------------------
# 可执行目标
# -----------------------------------------------------------------------------
add_executable(SilverTester
    src/应用/core/主程序.cpp
    src/基础/core/编码.cpp
    src/基础/core/运行时目录.cpp
    src/测试执行/core/测试包.cpp
    src/测试执行/core/测试层级状态.cpp
    src/测试执行/core/测试选择模型.cpp
    src/测试执行/core/进程执行.cpp
    src/测试执行/core/测试构建.cpp
    src/测试执行/core/结果解析.cpp
    src/测试执行/core/测试运行器.cpp
    src/测试执行/core/运行记录.cpp
    src/测试执行/core/测试报告.cpp
    src/测试执行/core/测试器设置.cpp
    src/测试执行/core/并行调度.cpp
    src/源码洞察/core/源码追踪.cpp
    src/源码洞察/core/用例源码索引.cpp
    src/界面/core/控制台选择菜单.cpp
    src/界面/core/测试界面.cpp
    src/界面/core/图形操作界面.cpp
)

target_include_directories(SilverTester PRIVATE
    "${SILVERTESTER_ROOT}/src/基础"
    "${SILVERTESTER_ROOT}/src/测试执行"
    "${SILVERTESTER_ROOT}/src/源码洞察"
    "${SILVERTESTER_ROOT}/src/界面"
    "${SILVERTESTER_ROOT}/external/Json"
    "${IMGUI_ROOT}"
    "${IMGUI_ROOT}/imgui"
    "${IMGUI_ROOT}/backends"
    "${BYJY_VULKAN_INCLUDE_DIR}"
)

if(MSVC)
    target_compile_options(SilverTester PRIVATE /utf-8 /MP)
    target_compile_definitions(SilverTester PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX SDL_MAIN_HANDLED)
endif()

target_link_libraries(SilverTester PRIVATE ImGui windowscodecs)

# 产物落在工程根目录，与既有各层「产物在层根」的习惯一致
set_target_properties(SilverTester PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${SILVERTESTER_ROOT}"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${SILVERTESTER_ROOT}"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${SILVERTESTER_ROOT}"
    RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${SILVERTESTER_ROOT}"
    RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL "${SILVERTESTER_ROOT}"
)
