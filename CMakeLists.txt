# KOF-Switch: satu susunan build untuk simulasi PC dan NRO Switch.
#   cmake -S . -B build -G Ninja -DPS2RECOMP=<PS2Recomp> -DGEN=<hasil terjemahan>
cmake_minimum_required(VERSION 3.20)
project(KOF_Switch LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
set(PS2RECOMP "" CACHE PATH "folder PS2Recomp")
set(GEN "" CACHE PATH "folder hasil ps2_recomp")
set(GAME_OPT "-O2" CACHE STRING "tingkat optimasi kode terjemahan")
set(BATCH 24 CACHE STRING "jumlah fungsi per berkas objek")
set(RT ${PS2RECOMP}/ps2xRuntime)

# Pecahan harus persis: lihat panduan performa 3.2.
add_compile_options(-w -fno-strict-aliasing -ffp-contract=off -fno-fast-math)
add_compile_definitions(PS2_RUNTIME_LOGS=1 PS2X_ENABLE_IOP_RPC_TRACE=1)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
  set(SSE2NEON "" CACHE PATH "folder sse2neon")
  include_directories(${SSE2NEON})
  add_compile_definitions(USE_SSE2NEON)
else()
  add_compile_options(-msse4.1)
endif()

file(GLOB_RECURSE IOP_SRC ${PS2RECOMP}/ps2xIOP/src/*.cpp)
add_library(iop STATIC ${IOP_SRC})
target_include_directories(iop PUBLIC ${PS2RECOMP}/ps2xIOP/include PRIVATE ${PS2RECOMP}/ps2xIOP/src)

file(GLOB_RECURSE RT_SRC ${RT}/src/lib/*.cpp)
list(FILTER RT_SRC EXCLUDE REGEX "ps2_(debug_panel|vita_runtime|android_runtime)\\.cpp$")
add_library(rt STATIC ${RT_SRC} runtime/kof_panggil.cpp runtime/kof_vu.cpp)
target_compile_definitions(rt PRIVATE PS2X_HAS_FFMPEG=0)
target_include_directories(rt PUBLIC ${CMAKE_SOURCE_DIR}/host ${CMAKE_SOURCE_DIR}/runtime ${GEN} ${RT}/include ${RT}/src/lib/Kernel)
target_link_libraries(rt PUBLIC iop)

file(GLOB GEN_SRC ${GEN}/*.cpp)
add_library(game OBJECT ${GEN_SRC})
target_link_libraries(game PRIVATE rt)
target_compile_options(game PRIVATE ${GAME_OPT} -ffunction-sections)
set_target_properties(game PROPERTIES UNITY_BUILD ON UNITY_BUILD_BATCH_SIZE ${BATCH})
target_precompile_headers(game PRIVATE ${RT}/include/ps2_runtime_macros.h ${RT}/include/ps2_runtime.h
  ${GEN}/ps2_recompiled_functions.h ${GEN}/ps2_recompiled_stubs.h ${RT}/include/ps2_syscalls.h ${RT}/include/ps2_stubs.h
  runtime/kof_panggil.h)

# Program mikro VU1 (tools/vu_terjemah.py)
set(GENVU "" CACHE PATH "folder hasil vu_terjemah.py")
file(GLOB VU_SRC ${GENVU}/*.cpp)
add_library(vu OBJECT ${VU_SRC})
target_include_directories(vu PRIVATE runtime)
target_compile_options(vu PRIVATE -O2)

# Perender: gsvk = inti umum, profil/kof = khusus game ini.
set(VULKAN_HEADERS "" CACHE PATH "folder include Vulkan-Headers")
add_library(gsvk STATIC gsvk/gsvk.cpp gsvk/alat.cpp gsvk/vram.cpp profil/kof/profil_kof.cpp)
target_include_directories(gsvk PUBLIC gsvk profil/kof ${VULKAN_HEADERS})
target_link_libraries(gsvk PUBLIC rt)

find_package(Threads)
if(SWITCH)
  add_executable(kof ${RT}/src/main.cpp host/host_switch.cpp $<TARGET_OBJECTS:game> $<TARGET_OBJECTS:vu>)
  target_link_libraries(kof PRIVATE gsvk rt nx)
else()
  add_executable(kof ${RT}/src/main.cpp host/host_sim.cpp host/layar_sim.cpp host/profil_sim.cpp $<TARGET_OBJECTS:game> $<TARGET_OBJECTS:vu>)
  target_link_libraries(kof PRIVATE gsvk rt Threads::Threads ${CMAKE_DL_LIBS})
endif()
