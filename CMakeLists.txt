cmake_minimum_required(VERSION 3.22)

# KDE Application Version, managed by release script
set (RELEASE_SERVICE_VERSION_MAJOR "26")
set (RELEASE_SERVICE_VERSION_MINOR "11")
set (RELEASE_SERVICE_VERSION_MICRO "70")
set (RELEASE_SERVICE_VERSION "${RELEASE_SERVICE_VERSION_MAJOR}.${RELEASE_SERVICE_VERSION_MINOR}.${RELEASE_SERVICE_VERSION_MICRO}")

project(Charta VERSION ${RELEASE_SERVICE_VERSION})

set(QT_REQUIRED_VERSION "6.6.0") # Remember to update the QT_DEPRECATED_WARNINGS_SINCE below
set(KF_REQUIRED_VERSION "5.240.0") # Remember to update the KF_DEPRECATED_WARNINGS_SINCE below

set(OKULAR_UI "" CACHE STRING "Which Charta user interface to build. Possible values: desktop, mobile, both. Default: desktop (except on Android, where it is 'mobile')")

set(FORCE_NOT_REQUIRED_DEPENDENCIES "" CACHE STRING "List (semicolon-separated) of dependencies that will be downgraded from REQUIRED to RECOMMENDED")

find_package(ECM ${KF_REQUIRED_VERSION} CONFIG REQUIRED)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH})

include(ECMInstallIcons)
include(ECMSetupVersion)
include(ECMOptionalAddSubdirectory)
include(GenerateExportHeader)
include(FeatureSummary)
include(ECMAddAppIcon)
include(KDECompilerSettings NO_POLICY_SCOPE)
include(KDEInstallDirs)
include(KDECMakeSettings)
include(ECMAddTests)
include(ECMAddAppIcon)
include(CMakePackageConfigHelpers)
include(ECMSetupQtPluginMacroNames)
include(ECMAddAndroidApk)

if (ANDROID AND (FORCE_NOT_REQUIRED_DEPENDENCIES STREQUAL ""))
    set(FORCE_NOT_REQUIRED_DEPENDENCIES "KF6Wallet;Qt6Qml;TIFF;LibSpectre;KExiv2Qt6;DjVuLibre;EPub;Discount;")
endif()

function(set_okular_optional_package_properties _name _props)
    if(NOT "${_props}" STREQUAL "PROPERTIES")
        message(FATAL_ERROR "PROPERTIES keyword is missing in set_okular_optional_package_properties() call.")
    endif()

    set(options) # none
    set(oneValueArgs DESCRIPTION URL PURPOSE)
    set(multiValueArgs) # none

    CMAKE_PARSE_ARGUMENTS(_SPP "${options}" "${oneValueArgs}" "${multiValueArgs}"  ${ARGN})

    if(_SPP_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "Unknown keywords given to set_okular_optional_package_properties(): \"${_SPP_UNPARSED_ARGUMENTS}\"")
    endif()

    set(DEPENDENCY_TYPE "REQUIRED")
    if (${_name} IN_LIST FORCE_NOT_REQUIRED_DEPENDENCIES)
        set(DEPENDENCY_TYPE "RECOMMENDED")
    endif()
    set_package_properties(${_name} PROPERTIES
        TYPE ${DEPENDENCY_TYPE}
        DESCRIPTION ${_SPP_DESCRIPTION}
        URL ${_SPP_URL}
        PURPOSE "${_SPP_PURPOSE} You can make the dependency optional adding ${_name} to the FORCE_NOT_REQUIRED_DEPENDENCIES cmake option"
    )
endfunction()

if(OKULAR_UI STREQUAL "")
    if(ANDROID)
        set(OKULAR_UI "mobile")
    else()
        set(OKULAR_UI "desktop")
    endif()
endif()

if(OKULAR_UI STREQUAL "desktop" OR OKULAR_UI STREQUAL "both")
    set(BUILD_DESKTOP ON)
else()
    set(BUILD_DESKTOP OFF)
endif()
if(OKULAR_UI STREQUAL "mobile" OR OKULAR_UI STREQUAL "both")
    include(ECMQmlModule)
    set(BUILD_MOBILE ON)
else()
    set(BUILD_MOBILE OFF)
endif()

# append the plugins from the install tree folder to the QT_PLUGIN_PATH
if(UNIX)
    set(ENV{QT_PLUGIN_PATH} "$ENV{QT_PLUGIN_PATH}:${KDE_INSTALL_FULL_QTPLUGINDIR}")
elseif(WIN32)
    set(ENV{QT_PLUGIN_PATH} "$ENV{QT_PLUGIN_PATH};${KDE_INSTALL_FULL_QTPLUGINDIR}")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

ecm_setup_version(${PROJECT_VERSION}
                  VARIABLE_PREFIX CHARTA
                  VERSION_HEADER "${CMAKE_CURRENT_BINARY_DIR}/core/version.h"
                  PACKAGE_VERSION_FILE "${CMAKE_CURRENT_BINARY_DIR}/Charta6ConfigVersion.cmake")

find_package(Qt6 ${QT_REQUIRED_VERSION} CONFIG REQUIRED COMPONENTS Core Test Widgets PrintSupport Svg Xml)

find_package(KF6 ${KF_REQUIRED_VERSION} REQUIRED COMPONENTS
    Archive
    Bookmarks
    Completion
    Config
    ConfigWidgets
    CoreAddons
    I18n
    KIO
    ThreadWeaver
    WindowSystem
    XmlGui
    IconThemes
)

if (NOT WIN32 AND NOT HAIKU)
    find_package(KF6Wallet ${KF_REQUIRED_VERSION})
    set_okular_optional_package_properties(KF6Wallet PROPERTIES
    PURPOSE "Required for document storing passwords in secure wallets.")
endif()
if(KF6Wallet_FOUND)
    set(HAVE_KWALLET 1)
else()
    set(HAVE_KWALLET 0)
endif()

find_package(Qt6Qml)
set_okular_optional_package_properties(Qt6Qml PROPERTIES
    PURPOSE "Required for supporting JavaScript in PDF documents")
if(TARGET Qt6::Qml)
    set(HAVE_JS 1)
else()
    set(HAVE_JS 0)
endif()

if (BUILD_DESKTOP)
    # shall we use DBus?
    # enabled per default on Linux & BSD systems
    set(USE_DBUS_DEFAULT OFF)
    if(UNIX AND NOT APPLE AND NOT ANDROID AND NOT HAIKU)
        set(USE_DBUS_DEFAULT ON)
    endif()
    option(USE_DBUS "Build components using DBus (used for interprocess communication, external open in same instance and various presentation related bits)" ${USE_DBUS_DEFAULT})
    if(USE_DBUS)
        find_package(Qt6DBus REQUIRED)
        set(HAVE_DBUS 1)
    endif()

    find_package(KF6 ${KF_REQUIRED_VERSION} REQUIRED COMPONENTS Parts ColorScheme Crash IconThemes TextWidgets WidgetsAddons)

    find_package(KF6Purpose)
    set_okular_optional_package_properties(KF6Purpose PROPERTIES
        DESCRIPTION "A framework for services and actions integration"
        PURPOSE "Required for enabling the share menu.")
    if (KF6Purpose_FOUND)
        set(HAVE_PURPOSE 1)
    else()
        set(HAVE_PURPOSE 0)
    endif()

    find_package(Qt6TextToSpeech ${QT_REQUIRED_VERSION} CONFIG)
    set_okular_optional_package_properties(Qt6TextToSpeech PROPERTIES
        PURPOSE "Enables speech features.")
    if (Qt6TextToSpeech_FOUND)
        set(HAVE_SPEECH 1)
    else()
        set(HAVE_SPEECH 0)
    endif()
endif()

if (BUILD_MOBILE)
    find_package(Qt6 ${QT_REQUIRED_VERSION} CONFIG REQUIRED COMPONENTS Qml Quick)
    find_package(KF6Kirigami2)
    set_package_properties(KF6Kirigami2 PROPERTIES
        DESCRIPTION "A QtQuick based components set"
        PURPOSE "Required at runtime by the mobile app"
        TYPE RUNTIME
    )
    find_package(KF6KirigamiAddons)
    set_package_properties(KF6KirigamiAddons PROPERTIES
        DESCRIPTION "A set of widgets for Kirigami along with  code to support them"
        PURPOSE "Required at runtime by the mobile app"
        TYPE RUNTIME
    )

    qt_policy(SET QTP0001 NEW)
endif()

if(NOT WIN32 AND NOT ANDROID AND NOT APPLE AND NOT HAIKU)
    if (Qt6Gui_VERSION VERSION_GREATER_EQUAL "6.10.0")
        find_package(Qt6GuiPrivate ${QT_REQUIRED_VERSION} REQUIRED)
    else()
        find_package(Qt6Gui REQUIRED COMPONENTS Private)
    endif()
    set(HAVE_X11 TRUE)
else()
    set(HAVE_X11 FALSE)
endif()

find_package(Qt6MultimediaWidgets ${QT_REQUIRED_VERSION} CONFIG)
set_okular_optional_package_properties(Qt6::MultimediaWidgets PROPERTIES
    PURPOSE "Required for documents with audio or video elements.")

if (TARGET Qt6::MultimediaWidgets)
    set(HAVE_MULTIMEDIA 1)
else()
    set(HAVE_MULTIMEDIA 0)
endif()

set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} ${CMAKE_SOURCE_DIR}/cmake/modules)

find_package(ZLIB REQUIRED)

# QPDF is used to write added, removed and reordered pages when saving a PDF
find_package(qpdf CONFIG QUIET)
if (TARGET qpdf::libqpdf)
    set(QPDF_LINK_TARGET qpdf::libqpdf)
else()
    find_package(PkgConfig QUIET)
    if (PkgConfig_FOUND)
        pkg_check_modules(QPDF QUIET IMPORTED_TARGET libqpdf)
    endif()
    if (TARGET PkgConfig::QPDF)
        set(QPDF_LINK_TARGET PkgConfig::QPDF)
    endif()
endif()

if (NOT QPDF_LINK_TARGET)
    include(FetchContent)

    # qpdf must be built as a static library, but BUILD_SHARED_LIBS must not outlive this block:
    # if it is still OFF when add_subdirectory(generators) is reached, kcoreaddons_add_plugin()
    # (KF6CoreAddonsMacros.cmake: "if (NOT BUILD_SHARED_LIBS) set(ARGS_STATIC ON)") builds every
    # document generator as a STATIC archive instead of a MODULE plugin, and its static branch
    # returns before setting LIBRARY_OUTPUT_DIRECTORY or creating an install() rule. No .so would
    # then be produced in ${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/charta_generators or installed, while
    # the app discovers generators at runtime only (KPluginMetaData::findPlugins("charta_generators")
    # in core/document.cpp) -- so the running app would silently keep using whatever stale plugin
    # .so an earlier configuration happened to leave in build/bin/charta_generators/.
    #
    # The options are therefore set as normal (non-cache) variables, which are visible inside the
    # qpdf subdirectory only. cmake_minimum_required(3.22) implies CMP0077 NEW, so qpdf's
    # option(BUILD_SHARED_LIBS ...) honours the normal variable and creates no cache entry. The
    # values in effect for the rest of Charta are restored below, because a normal variable set
    # here would otherwise also be inherited by add_subdirectory(generators).
    set(_charta_build_shared_libs_saved "${BUILD_SHARED_LIBS}")
    set(_charta_build_static_libs_saved "${BUILD_STATIC_LIBS}")
    set(_charta_build_doc_saved "${BUILD_DOC}")
    set(BUILD_SHARED_LIBS OFF)
    set(BUILD_STATIC_LIBS ON)
    set(BUILD_DOC OFF)
    set(BUILD_TOOLS OFF)
    set(BUILD_FUZZ_TARGETS OFF)
    set(INSTALL_CMAKE_PACKAGE OFF)
    set(REQUIRE_CRYPTO_GNUTLS OFF)
    set(REQUIRE_CRYPTO_OPENSSL OFF)
    set(USE_IMPL_CRYPTO_OPENSSL OFF)
    set(USE_IMPL_CRYPTO_GNUTLS OFF)
    set(USE_IMPL_CRYPTO_NATIVE ON)
    FetchContent_Declare(
        qpdf
        GIT_REPOSITORY https://github.com/qpdf/qpdf.git
        GIT_TAG v11.9.1
        GIT_SHALLOW TRUE
    )
    FetchContent_GetProperties(qpdf)
    if (NOT qpdf_POPULATED)
        FetchContent_Populate(qpdf)
        add_subdirectory(${qpdf_SOURCE_DIR} ${qpdf_BINARY_DIR} EXCLUDE_FROM_ALL)
    endif()
    if (TARGET libqpdf_object)
        target_compile_options(libqpdf_object PRIVATE -fexceptions -w)
        # qpdf only produces position-independent objects when it is not building a static
        # library (libqpdf/CMakeLists.txt:391-395 sets OBJECT_LIB_IS_PIC OFF as soon as
        # BUILD_STATIC_LIBS is ON, and then sets POSITION_INDEPENDENT_CODE to that value on
        # libqpdf_object; libqpdf.a is archived straight from those objects). Charta links
        # libqpdf.a into okularGenerator_poppler, which kcoreaddons_add_plugin() builds as a
        # MODULE -- a shared object -- so without PIC the final link fails with
        # "relocation ... can not be used when making a shared object; recompile with -fPIC".
        # Forcing the property here overrides what qpdf set a few lines earlier. On GCC/Linux
        # this needs none of qpdf's libqpdf_EXPORTS define, which only matters for __declspec
        # on Windows (include/qpdf/DLL.h).
        set_target_properties(libqpdf_object PROPERTIES POSITION_INDEPENDENT_CODE ON)
    endif()
    if (TARGET libqpdf)
        target_compile_options(libqpdf PRIVATE -fexceptions -w)
        # Belt and braces: qpdf compiles the static library from the object library above, but
        # if that ever changes to compiling the sources itself it would lose PIC again.
        set_target_properties(libqpdf PROPERTIES POSITION_INDEPENDENT_CODE ON)
        # qpdf's own sources are built with -w above, but its public headers are still compiled as part of
        # Charta's code (generator_pdf.cpp, part.cpp) and spam the build with third-party warnings. Hand the
        # include directory to consumers as a *system* include so GCC/Clang stay silent about those headers.
        get_target_property(_charta_qpdf_includes libqpdf INTERFACE_INCLUDE_DIRECTORIES)
        if (_charta_qpdf_includes)
            set_property(TARGET libqpdf APPEND PROPERTY INTERFACE_SYSTEM_INCLUDE_DIRECTORIES ${_charta_qpdf_includes})
        endif()
        unset(_charta_qpdf_includes)
        set(QPDF_LINK_TARGET libqpdf)
    endif()

    # Restore Charta's own defaults for everything configured after this block (generators, part,
    # shell, autotests). BUILD_SHARED_LIBS normally comes from KDECMakeSettings.cmake, which does
    # set(BUILD_SHARED_LIBS TRUE CACHE BOOL ...) without FORCE, i.e. it is stored once per build
    # directory and still honours -DBUILD_SHARED_LIBS=... on the command line -- so echo the saved
    # value back instead of hardcoding TRUE. If it was undefined at all, the empty value restored
    # here leaves it effectively off, exactly as before.
    set(BUILD_SHARED_LIBS "${_charta_build_shared_libs_saved}")
    set(BUILD_STATIC_LIBS "${_charta_build_static_libs_saved}")
    set(BUILD_DOC "${_charta_build_doc_saved}")
    unset(_charta_build_shared_libs_saved)
    unset(_charta_build_static_libs_saved)
    unset(_charta_build_doc_saved)
endif()

if (QPDF_LINK_TARGET)
    set(HAVE_QPDF 1)
    message(STATUS "QPDF found (${QPDF_LINK_TARGET}): saving PDFs with added, removed or reordered pages is supported")
else()
    message(WARNING "QPDF NOT found: saving PDFs with added, removed or reordered pages will use fallback tools (pdfseparate/pdfunite).")
endif()

find_package(Poppler "24.08.0" COMPONENTS Qt6)
set_okular_optional_package_properties(Poppler PROPERTIES
        PURPOSE "Support for PDF files in Charta.")

find_package(Freetype)
set_okular_optional_package_properties(Freetype PROPERTIES
        DESCRIPTION  "A font rendering engine"
        URL "https://www.freetype.org"
        PURPOSE "Provides freetype font support in the Charta DVI generator.")

find_package(TIFF)
set_okular_optional_package_properties(TIFF PROPERTIES
        DESCRIPTION  "A library for reading and writing TIFF formatted files,"
        URL "http://www.libtiff.org"
        PURPOSE "Support for TIFF files in Charta.")

set(LIBSPECTRE_MINIMUM_VERSION "0.2")
find_package(LibSpectre "${LIBSPECTRE_MINIMUM_VERSION}")
set_okular_optional_package_properties(LibSpectre PROPERTIES
        DESCRIPTION  "A PostScript rendering library"
        URL "https://libspectre.freedesktop.org"
        PURPOSE "Support for PS files in Charta.")

find_package(KExiv2Qt6 CONFIG)
set_okular_optional_package_properties(KExiv2Qt6 PROPERTIES
        DESCRIPTION  "Wrapper around Exiv2 library"
        URL "https://commits.kde.org/libkexiv2"
        PURPOSE "Support for exif rotation in image files.")

find_package(DjVuLibre "3.5.28")
set_okular_optional_package_properties(DjVuLibre PROPERTIES
        DESCRIPTION  "A library for dealing with DjVu formatted files"
        URL "https://djvulibre.djvuzone.org"
        PURPOSE "Support for DjVu files in Charta.")

find_package(EPub)
set_okular_optional_package_properties(EPub PROPERTIES
        DESCRIPTION  "A library for reading EPub documents"
        URL "http://sourceforge.net/projects/ebook-tools"
        PURPOSE "Support for EPub documents in Charta.")

find_package(QMobipocket6 "2" CONFIG)
set_okular_optional_package_properties(QMobiPocket6 PROPERTIES
        DESCRIPTION  "A library for reading Mobipocket documents"
        URL "https://commits.kde.org/kdegraphics-mobipocket"
        PURPOSE "Support for Mobipocket documents in Charta.")

find_package(Discount)
set_okular_optional_package_properties(Discount PROPERTIES
        DESCRIPTION "A library that gives you formatting functions suitable for marking down entire documents or lines of text"
        URL "https://www.pell.portland.or.us/~orc/Code/discount/"
        PURPOSE "Support for Markdown documents in Charta.")

add_definitions(-DTRANSLATION_DOMAIN="charta")
add_definitions(-DQT_DEPRECATED_WARNINGS_SINCE=0x060600)
add_definitions(-DKF_DEPRECATED_WARNINGS_SINCE=0x05F000)

if (Poppler_VERSION VERSION_LESS 24.10.0)
    add_definitions(-DHAVE_NEW_SIGNATURE_API=0)
else()
    add_definitions(-DHAVE_NEW_SIGNATURE_API=1)
endif()

if (Poppler_VERSION VERSION_LESS 24.12.0)
    add_definitions(-DHAVE_AUTOMATIC_SIGNATURE_FONT_SIZE=0)
else()
    add_definitions(-DHAVE_AUTOMATIC_SIGNATURE_FONT_SIZE=1)
endif()

include_directories(${CMAKE_CURRENT_SOURCE_DIR} core/synctex ${CMAKE_BINARY_DIR}/core)

option(BUILD_COVERAGE "Build the project with gcov support" OFF)

if(BUILD_COVERAGE)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fprofile-arcs -ftest-coverage")
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -lgcov")
endif()

add_subdirectory( icons ) # an own directory for multi-size icons retrieved by KIconThemeLoader
add_subdirectory( part )
if(BUILD_DESKTOP)
    add_subdirectory( shell )
endif()
add_subdirectory( generators )

if(BUILD_MOBILE)
    add_subdirectory( mobile )
endif()

if(BUILD_TESTING)
   # Charta's own test suite must be registered by Charta. This used to happen only by accident:
   # the fetched QPDF calls enable_testing() in its own CMakeLists, and that call enables testing
   # for the whole project. With the upstream QPDF suites labelled and excluded (see below), that
   # accident would have stopped working, so the call is made explicitly here.
   enable_testing()
   add_subdirectory( autotests )
endif()

include(OkularConfigureChecks.cmake)

if(NOT WIN32)
 set(MATH_LIB m)
else(NOT WIN32)
 set(MATH_LIB)
endif(NOT WIN32)

# chartacore

set(chartacore_SRCS
   core/action.cpp
   core/annotations.cpp
   core/area.cpp
   core/audioplayer.cpp
   core/bookmarkmanager.cpp
   core/chooseenginedialog.cpp
   core/document.cpp
   core/documentcommands.cpp
   core/fontinfo.cpp
   core/form.cpp
   core/generator.cpp
   core/generator_p.cpp
   core/misc.cpp
   core/movie.cpp
   core/observer.cpp
   core/debug.cpp
   core/latencylog.cpp
   core/latencysystem.cpp
   core/page.cpp
   core/pagecontroller.cpp
   core/pagesize.cpp
   core/pagetransition.cpp
   core/rotationjob.cpp
   core/scripter.cpp
   core/sound.cpp
   core/sourcereference.cpp
   core/textdocumentgenerator.cpp
   core/textdocumentsettings.cpp
   core/textpage.cpp
   core/tilesmanager.cpp
   core/utils.cpp
   core/view.cpp
   core/fileprinter.cpp
   core/printoptionswidget.cpp
   core/signatureutils.cpp
   core/script/event.cpp
   core/synctex/synctex_parser.c
   core/synctex/synctex_parser_utils.c
)
qt_add_resources(chartacore_SRCS
   core/script/builtin.qrc
)

ki18n_wrap_ui(chartacore_SRCS
   core/textdocumentsettings.ui
)

install( FILES
           core/action.h
           core/annotations.h
           core/area.h
           core/document.h
           core/fontinfo.h
           core/form.h
           core/generator.h
           core/global.h
           core/page.h
           core/pagesize.h
           core/pagetransition.h
           core/signatureutils.h
           core/sound.h
           core/sourcereference.h
           core/textdocumentgenerator.h
           core/textdocumentsettings.h
           core/textpage.h
           core/tile.h
           core/utils.h
           core/fileprinter.h
           core/printoptionswidget.h
           core/observer.h
           ${CMAKE_CURRENT_BINARY_DIR}/core/version.h
           ${CMAKE_CURRENT_BINARY_DIR}/core/chartacore_export.h
           ${CMAKE_CURRENT_BINARY_DIR}/settings_core.h
         DESTINATION ${KDE_INSTALL_INCLUDEDIR}/charta/core COMPONENT Devel)

install( FILES
           interfaces/configinterface.h
           interfaces/guiinterface.h
           interfaces/printinterface.h
           interfaces/saveinterface.h
           interfaces/viewerinterface.h
         DESTINATION ${KDE_INSTALL_INCLUDEDIR}/charta/interfaces COMPONENT Devel)

ki18n_wrap_ui(chartacore_SRCS
   core/chooseenginewidget.ui
)

kconfig_add_kcfg_files(chartacore_SRCS GENERATE_MOC conf/settings_core.kcfgc)

add_library(chartacore SHARED ${chartacore_SRCS})
generate_export_header(chartacore BASE_NAME chartacore EXPORT_FILE_NAME "${CMAKE_CURRENT_BINARY_DIR}/core/chartacore_export.h")
target_include_directories(chartacore PUBLIC "$<INSTALL_INTERFACE:${KDE_INSTALL_INCLUDEDIR}>")

if (ANDROID)
    set(fileName ${CMAKE_BINARY_DIR}/Okular5Core-android-dependencies.xml)
    file(WRITE "${fileName}" "<rules><dependencies><lib name='Okular5Core'><depends>\n"
                                "<bundled file='${KDE_INSTALL_PLUGINDIR}/okular/generators' />\n"
                             "</depends></lib></dependencies></rules>\n")
    install(FILES ${fileName} DESTINATION ${KDE_INSTALL_LIBDIR})
endif()


# Special handling for linking chartacore on OSX/Apple
IF(APPLE)
    SET(OKULAR_IOKIT "-framework IOKit" CACHE STRING "Apple IOKit framework")
ENDIF(APPLE)

# Extra library needed by imported synctex code on Windows
if(WIN32)
    set(SHLWAPI shlwapi)
endif(WIN32)

target_link_libraries(chartacore
PRIVATE
    ${OKULAR_IOKIT}
    ${SHLWAPI}
    KF6::Archive
    KF6::KIOCore
    KF6::KIOWidgets
    KF6::I18n
    KF6::ThreadWeaver
    KF6::Bookmarks
    Qt6::Svg
    ${MATH_LIB}
    ZLIB::ZLIB
PUBLIC  # these are included from the installed headers
    KF6::CoreAddons
    KF6::XmlGui
    KF6::ConfigGui
    Qt6::PrintSupport
    Qt6::Widgets
)
if (TARGET Qt6::MultimediaWidgets)
    target_link_libraries(chartacore PRIVATE Qt6::MultimediaWidgets)
endif()


if (KF6Wallet_FOUND)
    target_link_libraries(chartacore PRIVATE KF6::Wallet)
endif()
if (TARGET Qt6::Qml)
    target_sources(chartacore PRIVATE
            core/script/executor_js.cpp
            core/script/js_app.cpp
            core/script/js_data.cpp
            core/script/js_display.cpp
            core/script/js_document.cpp
            core/script/js_field.cpp
            core/script/js_fullscreen.cpp
            core/script/js_field.cpp
            core/script/js_spell.cpp
            core/script/js_util.cpp
            core/script/js_event.cpp
            core/script/js_ocg.cpp
            core/script/js_global.cpp
    )
    target_link_libraries(chartacore PRIVATE Qt6::Qml)
endif()

set_target_properties(chartacore PROPERTIES VERSION 4.0.0 SOVERSION 4 OUTPUT_NAME Charta6Core EXPORT_NAME Core)

install(TARGETS chartacore EXPORT Charta6Targets ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})

install(FILES conf/okular.kcfg DESTINATION ${KDE_INSTALL_KCFGDIR})
install(FILES conf/okular_core.kcfg DESTINATION ${KDE_INSTALL_KCFGDIR})

if(BUILD_DESKTOP)
  # okularpart
  set(okularpart_SRCS
    gui/certificatemodel.cpp
    gui/debug_ui.cpp
    gui/guiutils.cpp
    gui/pagepainter.cpp
    gui/signatureguiutils.cpp
    gui/signaturemodel.cpp
    gui/tocmodel.cpp
    part/preferencesdialog.cpp
    part/dlgaccessibility.cpp
    part/dlgdebug.cpp
    part/dlgeditor.cpp
    part/dlggeneral.cpp
    part/dlgannotations.cpp
    part/dlgperformance.cpp
    part/dlgpresentation.cpp
    part/editannottooldialog.cpp
    part/editdrawingtooldialog.cpp
    part/widgetannottools.cpp
    part/widgetconfigurationtoolsbase.cpp
    part/widgetdrawingtools.cpp
    part/part.cpp
    part/extensions.cpp
    part/embeddedfilesdialog.cpp
    part/actionbar.cpp
    part/annotationactionhandler.cpp
    part/annotationcolorhistory.cpp
    part/annotwindow.cpp
    part/annotationmodel.cpp
    part/annotationlayerswidget.cpp
    part/annotationpopup.cpp
    part/annotationpropertiesdialog.cpp
    part/annotationproxymodels.cpp
    part/annotationtools.cpp
    part/annotationwidgets.cpp
    part/bookmarklist.cpp
    part/certificateviewer.cpp
    part/colormodemenu.cpp
    part/cursorwraphelper.cpp
    part/drawingtoolactions.cpp
    part/fileprinterpreview.cpp
    part/findbar.cpp
    part/formwidgets.cpp
    part/kleopatraintegration.h
    part/kleopatraintegration.cpp
    part/ktreeviewsearchline.cpp
    part/latexrenderer.cpp
    part/minibar.cpp
    part/okmenutitle.cpp
    part/pageitemdelegate.cpp
    part/pagesizelabel.cpp
    part/pageviewannotator.cpp
    part/pageviewmouseannotation.cpp
    part/pageview.cpp
    part/magnifierview.cpp
    part/pageviewutils.cpp
    part/presentationsearchbar.cpp
    part/presentationwidget.cpp
    part/propertiesdialog.cpp
    part/revisionviewer.cpp
    part/searchlineedit.cpp
    part/searchwidget.cpp
    part/sidebar.cpp
    part/side_reviews.cpp
    part/thumbnaillist.cpp
    part/toc.cpp
    part/toggleactionmenu.cpp
    part/videowidget.cpp
    part/signaturepartutils.cpp
    part/signaturepartutilskeydelegate.cpp
    part/signaturepartutilsrecentimagesmodel.cpp
    part/signaturepartutilsimageitemdelegate.cpp
    part/signaturepropertiesdialog.cpp
    part/signaturepanel.cpp
    part/signingcertificatelistmodel.cpp
    part/newpagedialog.cpp
    part/blankpageswriter.cpp
    part/documentbuildersource.cpp
    part/documentbuildermodel.cpp
    part/documentbuilderexport.cpp
    part/documentbuilder.cpp
    part/pagerangeinputdialog.cpp
    part/imagepagesettingsdialog.cpp
    part/part.qrc
  )
  ki18n_wrap_ui(okularpart_SRCS part/selectcertificatedialog.ui)

if (Qt6TextToSpeech_FOUND)
   set(okularpart_SRCS ${okularpart_SRCS}
      part/tts.cpp)
endif()

kconfig_add_kcfg_files(okularpart_SRCS GENERATE_MOC conf/settings.kcfgc)

add_library(okularpart SHARED ${okularpart_SRCS})
generate_export_header(okularpart BASE_NAME okularpart)

target_link_libraries(okularpart chartacore
    ${MATH_LIB}
    Qt6::Svg
    KF6::Archive
    KF6::Bookmarks
    KF6::I18n
    KF6::IconThemes
    KF6::KIOCore
    KF6::KIOWidgets
    KF6::Parts
    KF6::WindowSystem
    KF6::TextWidgets
    KF6::ColorScheme
)
if (TARGET Qt6::DBus)
    target_link_libraries(okularpart Qt6::DBus)
endif()
if (TARGET Qt6::MultimediaWidgets)
    target_link_libraries(okularpart Qt6::MultimediaWidgets)
endif()

if(KF6Wallet_FOUND)
    target_link_libraries(okularpart KF6::Wallet)
endif()

if (KF6Purpose_FOUND)
    target_link_libraries(okularpart KF6::PurposeWidgets)
endif()

if (HAVE_QPDF)
    # The Document Builder reads page metadata from imported PDFs and writes the composed document,
    # both with QPDF. The very same static libqpdf.a is already linked into every generator plugin;
    # hiding its symbols here keeps the two copies from interposing on each other. --exclude-libs is
    # an ELF linker option, so it is applied on ELF platforms only.
    target_link_libraries(okularpart ${QPDF_LINK_TARGET})
    target_compile_options(okularpart PRIVATE -fexceptions)
    # QPDF's headers throw, so make the intent explicit for the export translation unit as well.
    set_source_files_properties(part/documentbuilderexport.cpp PROPERTIES COMPILE_OPTIONS "-fexceptions")
    if (UNIX AND NOT APPLE)
        target_link_options(okularpart PRIVATE "LINKER:--exclude-libs,libqpdf.a")
    endif()
endif()

set_target_properties(okularpart PROPERTIES PREFIX "")
set_target_properties(okularpart PROPERTIES LIBRARY_OUTPUT_DIRECTORY ${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/kf6/parts)

if (Qt6TextToSpeech_FOUND)
   target_link_libraries(okularpart Qt6::TextToSpeech)
endif()

#instead install the part to this path so it can be found
install(TARGETS okularpart DESTINATION ${KDE_INSTALL_PLUGINDIR}/kf6/parts/ )

# The XMLGUI .rc files are embedded in the part and the shell binaries through
# their .qrc resources, but KXMLGUI looks for them on disk first (in the
# component's data directory, e.g. ${KDE_INSTALL_DATADIR}/kxmlgui5/okular) and
# only falls back to the embedded copy. Install them as well so that a stale
# copy from an older installation can never shadow the current one.
install(FILES part/part.rc part/part-viewermode.rc
        DESTINATION ${KDE_INSTALL_KXMLGUIDIR}/okular)

endif()# End of BUILD_DESKTOP if


########### install files ###############

install(FILES charta.categories  DESTINATION  ${KDE_INSTALL_LOGGINGCATEGORIESDIR})

ki18n_install(po)

########### cmake files #################

set(CMAKECONFIG_INSTALL_DIR "${KDE_INSTALL_CMAKEPACKAGEDIR}/Charta6")
configure_package_config_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/Charta6Config.cmake.in"
  "${CMAKE_CURRENT_BINARY_DIR}/Charta6Config.cmake"
  INSTALL_DESTINATION  ${CMAKECONFIG_INSTALL_DIR}
)

install(FILES
  "${CMAKE_CURRENT_BINARY_DIR}/Charta6Config.cmake"
  "${CMAKE_CURRENT_BINARY_DIR}/Charta6ConfigVersion.cmake"
  DESTINATION "${CMAKECONFIG_INSTALL_DIR}"
  COMPONENT Devel
)

install(EXPORT Charta6Targets DESTINATION "${CMAKECONFIG_INSTALL_DIR}" FILE Charta6Targets.cmake NAMESPACE Charta::)

install(FILES
   core/stamps.svg
   DESTINATION ${KDE_INSTALL_DATADIR}/charta/pics)

########### summary #################

feature_summary(WHAT ALL FATAL_ON_MISSING_REQUIRED_PACKAGES)

message("-- Building Desktop User Interface: ${BUILD_DESKTOP}")
message("-- Building Mobile Interface: ${BUILD_MOBILE}")
message("")
