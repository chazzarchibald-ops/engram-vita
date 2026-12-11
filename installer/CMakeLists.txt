cmake_minimum_required(VERSION 3.16)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  if(DEFINED ENV{VITASDK})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
  else()
    message(FATAL_ERROR "Please define VITASDK to point to your SDK path!")
  endif()
endif()

project(engram_installer C)
include("${VITASDK}/share/vita.cmake" REQUIRED)

set(VITA_APP_NAME "Engram Installer")
set(VITA_TITLEID "ENGR00001")
set(VITA_VERSION "02.00")

# The engram.suprx the VPK carries: Engram's own build, next door.
set(ENGRAM_SUPRX "${CMAKE_CURRENT_SOURCE_DIR}/../build/engram.suprx" CACHE FILEPATH "engram.suprx to bundle")
if(NOT EXISTS "${ENGRAM_SUPRX}")
  message(FATAL_ERROR "No engram.suprx at ${ENGRAM_SUPRX}: build Engram first, or pass -DENGRAM_SUPRX=<path>")
endif()

# And its kernel plugin, which Engram 2.0 calls from SceShell's start.
set(ENGRAM_KERNEL "${CMAKE_CURRENT_SOURCE_DIR}/../kernel/build/engram_kernel.skprx" CACHE FILEPATH "engram_kernel.skprx to bundle")
if(NOT EXISTS "${ENGRAM_KERNEL}")
  message(FATAL_ERROR "No engram_kernel.skprx at ${ENGRAM_KERNEL}: build kernel/ first, or pass -DENGRAM_KERNEL=<path>")
endif()

# The Engram version this installer carries: what "Check for a new version"
# compares the latest release on GitHub with.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/../engram.h" ENGRAM_VERSION_LINE REGEX "#define ENGRAM_VERSION ")
string(REGEX REPLACE ".*\"([0-9.]+)\".*" "\\1" ENGRAM_VERSION "${ENGRAM_VERSION_LINE}")
if(NOT ENGRAM_VERSION MATCHES "^[0-9]+(\\.[0-9]+)*$")
  message(FATAL_ERROR "No ENGRAM_VERSION in ../engram.h")
endif()

# For trying the update on a console before a release is the latest one, and
# never for a release: -DUPDATE_TEST_TAG=1.6 -DUPDATE_TEST_HAVE=1.5 makes an
# installer that says it carries Engram 1.5 and asks GitHub for the 1.6 release
# by its tag, which finds a pre-release too. Its screen says "Update test".
set(UPDATE_TEST_TAG "" CACHE STRING "Test build: the release tag to ask GitHub for")
set(UPDATE_TEST_HAVE "" CACHE STRING "Test build: the Engram version to say it carries")
if(UPDATE_TEST_TAG AND UPDATE_TEST_HAVE)
  set(ENGRAM_VERSION "${UPDATE_TEST_HAVE}")
endif()

add_executable(engram_installer main.c gfx.c liquid.c files.c net.c json.c sha256.c sha1.c headbin.c package.c unzip.c gfonts.c gcatalog.c fontbrowser.c fonttrim.c tap.c
               update.c projects.c lookup.c png.c live.c qrcodegen/qrcodegen.c)
target_compile_definitions(engram_installer PRIVATE ENGRAM_VERSION="${ENGRAM_VERSION}")
if(UPDATE_TEST_TAG)
  target_compile_definitions(engram_installer PRIVATE UPDATE_TEST_TAG="${UPDATE_TEST_TAG}")
endif()
# -O3: the liquid is drawn on the CPU.
target_compile_options(engram_installer PRIVATE -O3 -Wall)
# live.c at -O2: at -O3 vita-elf-create crashed on the result in the Tweaks Reborn installer, a fork of
# this one, once it fetched bubbles. It only talks to GitHub.
set_source_files_properties(live.c PROPERTIES COMPILE_OPTIONS "-O2")
target_link_libraries(engram_installer
  SceDisplay_stub
  SceCtrl_stub
  SceSysmodule_stub
  SceTouch_stub
  ScePower_stub
  ScePvf_stub
  SceIofilemgr_stub
  SceSysmem_stub
  SceLibKernel_stub
  SceKernelThreadMgr_stub
  SceAppMgr_stub
  SceAppUtil_stub
  ScePromoterUtil_stub
  # HTTPS: curl on mbedTLS (vdpm install mbedtls curl-mbedtls)
  curl
  mbedtls
  mbedx509
  mbedcrypto
  pthread
  zstd
  z
  SceRtc_stub
  SceKernelModulemgr_stub
  SceProcessmgr_stub
  SceNet_stub
  SceNetCtl_stub
  m
)

# The updater's param.sfo. To update itself the installer installs this same
# eboot.bin under a second title ID, and that app puts the new version in
# (update.c). Its package header is made on the console from the installer's own.
set(UPDATER_SFO "${CMAKE_CURRENT_BINARY_DIR}/updater_param.sfo")
add_custom_command(OUTPUT "${UPDATER_SFO}"
  COMMAND ${VITA_MKSFOEX} -s APP_VER=01.00 -s TITLE_ID=ENGR00002 "Engram Updater" "${UPDATER_SFO}"
  COMMENT "Generating the updater's param.sfo"
  VERBATIM
)
add_custom_target(updater_sfo ALL DEPENDS "${UPDATER_SFO}")

# UNSAFE: the installer writes to ur0:tai and ur0:data.
vita_create_self(eboot.bin engram_installer UNSAFE)
vita_create_vpk(engram_installer.vpk ${VITA_TITLEID} eboot.bin
  VERSION ${VITA_VERSION}
  NAME ${VITA_APP_NAME}
  FILE ${ENGRAM_SUPRX} engram.suprx
  FILE ${ENGRAM_KERNEL} engram_kernel.skprx
  FILE ${UPDATER_SFO} updater/param.sfo
  # the other projects' own bubble pictures, for their emblems (make_photos.py makes them)
  FILE icons/tweaks_48.rgb icons/tweaks_48.rgb
  FILE icons/tweaks_34.rgb icons/tweaks_34.rgb
  FILE icons/cyberflow_48.rgb icons/cyberflow_48.rgb
  FILE icons/cyberflow_34.rgb icons/cyberflow_34.rgb
  # the fonts the app's text is in (SIL Open Font License: the licence goes with them)
  FILE font/Poppins-Regular.ttf font/Poppins-Regular.ttf
  FILE font/OFL-Poppins.txt font/OFL-Poppins.txt
  FILE font/Righteous-Regular.ttf font/Righteous-Regular.ttf
  FILE font/OFL-Righteous.txt font/OFL-Righteous.txt
  FILE licenses/curl.txt licenses/curl.txt
  FILE licenses/mbedtls.txt licenses/mbedtls.txt
  FILE licenses/qrcodegen.txt licenses/qrcodegen.txt
  FILE sce_sys/icon0.png sce_sys/icon0.png
  FILE sce_sys/livearea/contents/bg.png sce_sys/livearea/contents/bg.png
  FILE sce_sys/livearea/contents/startup.png sce_sys/livearea/contents/startup.png
  FILE sce_sys/livearea/contents/template.xml sce_sys/livearea/contents/template.xml
)
