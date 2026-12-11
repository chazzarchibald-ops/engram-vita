cmake_minimum_required(VERSION 3.10)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
endif()

project(engram_kernel C)
include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -std=gnu17 -Wall -Wextra -O2 -nostdlib -mgeneral-regs-only -fno-tree-vectorize")
# No VFP or NEON in kernel code: hooks run inside SceShell's own calls, and
# the compiler had put 658 vector instructions in (2026-12-02).

add_executable(engram_kernel main.c cover.c)

target_link_libraries(engram_kernel
  taihenForKernel_stub
  taihenModuleUtils_stub
  SceSysclibForDriver_stub
  SceIofilemgrForDriver_stub
  SceThreadmgrForDriver_stub
  SceSysmemForDriver_stub
  SceSysrootForKernel_stub
  SceSysrootForDriver_stub
  SceKernelSuspendForDriver_stub
  ScePowerForDriver_stub
  SceRtcForDriver_stub
  SceRegMgrForDriver_stub
  SceDisplayForDriver_stub
  SceCtrlForDriver_stub
  SceTouchForDriver_stub
  SceProcessmgrForDriver_stub
)

set_target_properties(engram_kernel PROPERTIES LINK_FLAGS "-nostdlib")

vita_create_self(engram_kernel.skprx engram_kernel CONFIG exports.yml UNSAFE)

# Engram imports engram_kernel_music by hand, weakly, in its paf_stubs.S
# (library EngramKernel 0x5FDCDED4, function 0x982D1882, from vita-libs-gen).
