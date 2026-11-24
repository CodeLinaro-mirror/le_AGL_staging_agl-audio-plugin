PROJECT(agl-audio-plugin C)

CMAKE_MINIMUM_REQUIRED(VERSION 2.8.8)
SET(CMAKE_BUILD_TYPE Debug)
SET(CMAKE_POSITION_INDEPENDENT_CODE ON)

SET(PROJECT_NAME "AGL Audio Policy Plugin")
SET(PROJECT_PRETTY_NAME "AGL Audio PulseAudio Policy Plugin")
SET(PROJECT_DESCRIPTION "AGL PulseAudio plugin, forked from module-murphy-ivi")
SET(PROJECT_VERSION "0.1")
SET(PROJECT_URL "https://github.com/Tarnyko/sample-policy-plugin")
set(PACKAGE_VERSION "${PULSEAUDIO_VERSION}")

INCLUDE(FindPkgConfig)
INCLUDE(GNUInstallDirs)

###########################################################################

link_libraries(-Wl,--as-needed -Wl,--gc-sections)

add_compile_options(-Wall -Wextra -Wconversion)
add_compile_options(-Wno-unused-parameter -Wno-unused-variable -Wno-unused-but-set-variable)
add_compile_options(-Wno-parentheses) # this syntax is heavily used
add_compile_options(-Wno-sign-compare -Wno-sign-conversion)
add_compile_options(-Werror=maybe-uninitialized)
add_compile_options(-Werror=implicit-function-declaration)
add_compile_options(-ffunction-sections -fdata-sections)

SET(GVM_TYPE "" CACHE STRING "GVM type")
if (GVM_TYPE)
	add_definitions(-DENABLE_VAPM)
	link_libraries(dl)
	SET(extra_source_gvm "agl_vapm.c")
endif()

if (TARGET_BOARD_PLATFORM STREQUAL "qtiquingvm8295")
        add_definitions("-DPLATFORM_MSMMAKENA")
elseif (TARGET_BOARD_PLATFORM STREQUAL "sa8295")
        add_definitions("-DPLATFORM_MSMMAKENA")
elseif (TARGET_BOARD_PLATFORM STREQUAL "lemans")
        add_definitions("-DPLATFORM_LEMANS")
elseif (TARGET_BOARD_PLATFORM STREQUAL "monaco")
	add_definitions("-DPLATFORM_MONACO")
elseif (TARGET_BOARD_PLATFORM STREQUAL "gvm-gen4-5")
	add_definitions("-DPLATFORM_GVMGEN4-5")
elseif (TARGET_BOARD_PLATFORM STREQUAL "gvm-gen5")
	add_definitions("-DPLATFORM_GVMGEN5")
elseif (TARGET_BOARD_PLATFORM STREQUAL "sa6155")
        add_definitions("-DPLATFORM_MSMSTEPPE")
elseif (TARGET_BOARD_PLATFORM STREQUAL "quin-gvm-gen4" OR TARGET_BOARD_PLATFORM STREQUAL "quin-gvm-gen4-2" OR TARGET_BOARD_PLATFORM STREQUAL "quin-gvm-gen4-5" OR TARGET_BOARD_PLATFORM STREQUAL "quin-gvm-lemans" OR TARGET_BOARD_PLATFORM STREQUAL "quin-gvm-monaco")
        add_definitions("-DPLATFORM_GVM")
else ()
        add_definitions("-DPLATFORM_MSMNILE")
endif()

if (AUDIO_ARCH STREQUAL "audio_reach")
add_definitions("-DENABLE_AR")
endif()

if (AUDIO_ARCH STREQUAL "audio_awe")
add_definitions("-DENABLE_AWE")
endif()
###########################################################################

FIND_LIBRARY(ALSA_LIBS asound)
link_libraries(${ALSA_LIBS})

PKG_CHECK_MODULES(dependencies REQUIRED json-c pulseaudio-module-devel)
PKG_GET_VARIABLE(plugin_install_dir pulseaudio-module-devel modlibexecdir)

ADD_DEFINITIONS(${dependencies_CFLAGS})
SET(include_dirs ${INCLUDE_DIRS} ${dependencies_INCLUDE_DIRS})
SET(link_libraries ${LINK_LIBRARIES} ${dependencies_LIBRARIES})
STRING(REGEX REPLACE ";" " " link_flags "${dependencies_LDFLAGS}" "")
############################################################

ADD_LIBRARY(agl-audio-plugin MODULE module.c audiomgr.c classify.c config.c discover.c loopback.c node.c router.c snd_card_utils.c socketif.c switch.c tracker.c utils.c zone.c ${extra_source_gvm} pulseaudio-agl.cfg)
INCLUDE_DIRECTORIES(${include_dirs})
TARGET_LINK_LIBRARIES(agl-audio-plugin ${link_libraries})
SET_TARGET_PROPERTIES(agl-audio-plugin PROPERTIES PREFIX ""
                                           LINK_FLAGS "${link_flags} -Wl,-rpath=${plugin_install_dir}")

INSTALL(TARGETS agl-audio-plugin
        LIBRARY DESTINATION ${plugin_install_dir})
if (AUDIO_ARCH STREQUAL "audio_reach")
        INSTALL(FILES pulseaudio-agl-ar.cfg
        DESTINATION ${CMAKE_INSTALL_SYSCONFDIR}/pulse)
elseif (AUDIO_ARCH STREQUAL "audio_awe")
        INSTALL(FILES pulseaudio-agl-awe.cfg
        DESTINATION ${CMAKE_INSTALL_SYSCONFDIR}/pulse)
else ()
INSTALL(FILES pulseaudio-agl.cfg
        DESTINATION ${CMAKE_INSTALL_SYSCONFDIR}/pulse)
endif()

# Use GLIB for strlcpy
pkg_check_modules(GLIB_PKG glib-2.0)
set ( CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -DUSE_GLIB" )
set ( CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -lglib-2.0" )
target_include_directories(agl-audio-plugin PUBLIC ${GLIB_PKG_INCLUDE_DIRS})
include_directories(${GLIB_PKG_INCLUDE_DIRS})
target_link_libraries(agl-audio-plugin glib-2.0)

add_definitions(-Dstrlcpy=g_strlcpy -include glib.h)
