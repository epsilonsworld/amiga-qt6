# Generated from minimal.pro.

#####################################################################
## QAmigaIntegrationPlugin Plugin:
#####################################################################

# qt_find_package(WrapFREETYPE PROVIDED_TARGETS WrapFREETYPE::WrapFREETYPE) # special case

qt_internal_add_plugin(QAmigaIntegrationPlugin
    OUTPUT_NAME amiga
    PLUGIN_TYPE platforms
    DEFAULT_IF ${QT_QPA_DEFAULT_PLATFORM} MATCHES amiga # special case
    SOURCES
        main.cpp
        qamigacommon.h qamigacommon.cpp
        qamigaclipboard.h qamigaclipboard.cpp
        qamigaeventdispatcher.h qamigaeventdispatcher.cpp
        qamigaglbackingstore.cpp qamigaglbackingstore.h
        qamigaglcontext.cpp qamigaglcontext.h
        # qamigaglwindow.cpp qamigaglwindow.h
        qamigaintegration.cpp qamigaintegration.h
        qamigaoffscreensurface.h qamigaoffscreensurface.cpp
        qamigawindow.cpp qamigawindow.h
        qamigaworkbench.cpp qamigaworkbench.h
    DEFINES
        QT_NO_FOREACH
    LIBRARIES
        Qt::Core
        Qt::CorePrivate
        Qt::Gui
        Qt::GuiPrivate
        Qt::OpenGL
        Qt::OpenGLPrivate
)

# EPM: AmigaOne A1222 (SPE) builds call ogles2.library, a classic hard-float library, through
# small wrappers for the GL functions that take float arguments. The wrappers must be compiled
# with the CLASSIC compiler: pass -DEPM_GLBRIDGE_CC=<classic ppc-amigaos-gcc> when configuring
# an SPE build. (epm_glbridge_hf.c and epm_glbridge.h are made by epm_glbridge_gen.py.)
if(EPM_GLBRIDGE_CC)
    set(_epm_glbridge_obj "${CMAKE_CURRENT_BINARY_DIR}/epm_glbridge_hf.o")
    add_custom_command(OUTPUT "${_epm_glbridge_obj}"
        COMMAND "${EPM_GLBRIDGE_CC}" -O2 -msdata=none -fno-common -c "${CMAKE_CURRENT_SOURCE_DIR}/epm_glbridge_hf.c" -o "${_epm_glbridge_obj}"
        COMMAND "${CMAKE_OBJCOPY}" --remove-section .gnu.attributes "${_epm_glbridge_obj}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/epm_glbridge_hf.c"
        COMMENT "Classic hard-float GL bridge for the SPE build")
    set_source_files_properties("${_epm_glbridge_obj}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
    target_sources(QAmigaIntegrationPlugin PRIVATE "${_epm_glbridge_obj}")
    target_compile_definitions(QAmigaIntegrationPlugin PRIVATE EPM_GLBRIDGE)
endif()

#### Keys ignored in scope 1:.:.:minimal.pro:<TRUE>:
# OTHER_FILES = "minimal.json"

## Scopes:
#####################################################################

# qt_internal_extend_target(QAmigaIntegrationPlugin CONDITION QT_FEATURE_freetype
#     LIBRARIES
#         WrapFREETYPE::WrapFREETYPE
# )

#### Keys ignored in scope 3:.:.:minimal.pro:NOT TARGET___equals____ss_QT_DEFAULT_QPA_PLUGIN:
# PLUGIN_EXTENDS = "-"
