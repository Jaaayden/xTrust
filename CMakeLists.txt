cmake_minimum_required(VERSION 3.12)
project(xTrust)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

option(NIGHTLY_BUILD    "Set if built nightly.")

if(NIGHTLY_BUILD)
    set(PROJ_VER "${GIT_HASH}-nightly")
elseif(DEFINED REL_VER)
    set(PROJ_VER "${REL_VER}")
else()
    set(PROJ_VER "dev")
endif()

add_compile_definitions(PROJ_VER="${PROJ_VER}")
message("PROJ_VER=${PROJ_VER}")

set(QT_COMPONENTS
    Core
    Concurrent
    Gui
    Widgets
    Network
)
if(NOT APPLE AND NOT WIN32)
    list(APPEND QT_COMPONENTS WebEngineWidgets WebChannel)
endif()

find_package(Qt6 6.5 COMPONENTS ${QT_COMPONENTS} REQUIRED)


set(SOURCE_FILES
    main.cpp
    presentation/main/mainwindow.cpp
    presentation/main/mainwindowcoordinator.cpp
    presentation/main/profilecardwidget.cpp
    presentation/coordinators/authdialogcoordinator.cpp
    presentation/coordinators/connectionuicontroller.cpp
    application/applicationlogger.cpp
    application/commandlineoptions.cpp
    application/coreprocess.h
    application/connectionmanager.cpp
    application/connectionsession.cpp
    application/profilebackup.cpp
    application/profileservice.cpp
    application/settingsmigrator.cpp
    application/systemproxysession.cpp
    application/defaultsettings.cpp
    infrastructure/coreprocess/corecommandbuilder.cpp
    infrastructure/coreprocess/consoleoutputdecoder.cpp
    infrastructure/coreprocess/coreexecutable.cpp
    infrastructure/coreprocess/devicetrust.cpp
    infrastructure/coreprocess/coreoutputbuffer.cpp
    infrastructure/coreprocess/coreoutputparser.cpp
    core/connectionconflict.cpp
    core/connectionsessionstate.cpp
    infrastructure/logging/applicationlogfile.cpp
    infrastructure/platform/autostart.cpp
    infrastructure/platform/privileges.cpp
    infrastructure/settings/settingsprofileloader.cpp
    infrastructure/storage/applicationpaths.cpp
    infrastructure/update/appupdater.cpp
    infrastructure/update/updatechecker.cpp
    infrastructure/platform/platformsystemproxybackend.cpp
    infrastructure/platform/systemproxyfunctions.cpp
    infrastructure/coreprocess/coreprocessrunner.cpp
    presentation/presentationhelpers.cpp
    presentation/platform/windowshortcutfilter.cpp
    presentation/widgets/toggleswitch.cpp
    presentation/dialogs/extrasettingwindow/extrasettingwindow.cpp
    presentation/dialogs/appsettingswindow/appsettingswindow.cpp
    presentation/dialogs/settingwindow/settingwindow.cpp
    presentation/dialogs/loginwindow/loginwindow.cpp
    presentation/dialogs/sudowindow/sudowindow.cpp
    presentation/dialogs/ssologinwebview/ssologinwebview.cpp
    presentation/dialogs/authinfowindow/authinfowindow.cpp
    presentation/dialogs/configurationguidedialog/configurationguidedialog.cpp
    presentation/dialogs/graphcaptchawindow/graphcaptchawindow.cpp
    presentation/dialogs/graphcaptchawindow/captchacanvas.cpp
    presentation/dialogs/updatedialog/updatedialog.cpp
    infrastructure/settings/profilemanager.cpp
    resource.qrc
)

include_directories(${CMAKE_CURRENT_SOURCE_DIR})

if (WIN32)
    message("Building for Windows")

    enable_language("RC")

    set(WEBVIEW2_NUGET_VERSION "1.0.4402.50" CACHE STRING "Microsoft.Web.WebView2 NuGet version")
    set(WEBVIEW2_SDK_DIR "${CMAKE_BINARY_DIR}/webview2-sdk" CACHE PATH "Path to extracted Microsoft.Web.WebView2 SDK")
    set(WEBVIEW2_NUGET_FILE "${CMAKE_BINARY_DIR}/microsoft.web.webview2.${WEBVIEW2_NUGET_VERSION}.nupkg")
    if(NOT EXISTS "${WEBVIEW2_SDK_DIR}/build/native/include/WebView2.h")
        if(NOT EXISTS "${WEBVIEW2_NUGET_FILE}")
            message(STATUS "Downloading Microsoft.Web.WebView2 ${WEBVIEW2_NUGET_VERSION}...")
            file(DOWNLOAD
                "https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/${WEBVIEW2_NUGET_VERSION}/microsoft.web.webview2.${WEBVIEW2_NUGET_VERSION}.nupkg"
                "${WEBVIEW2_NUGET_FILE}"
                STATUS WEBVIEW2_DL_STATUS
                SHOW_PROGRESS
            )
            list(GET WEBVIEW2_DL_STATUS 0 WEBVIEW2_DL_CODE)
            if(NOT WEBVIEW2_DL_CODE EQUAL 0)
                file(REMOVE "${WEBVIEW2_NUGET_FILE}")
                message(FATAL_ERROR "Failed to download WebView2 SDK: ${WEBVIEW2_DL_STATUS}")
            endif()
        endif()
        file(MAKE_DIRECTORY "${WEBVIEW2_SDK_DIR}")
        file(ARCHIVE_EXTRACT INPUT "${WEBVIEW2_NUGET_FILE}" DESTINATION "${WEBVIEW2_SDK_DIR}")
    endif()

    set(_wv2_arch_hint "${CMAKE_GENERATOR_PLATFORM}")
    if(NOT _wv2_arch_hint)
        set(_wv2_arch_hint "${CMAKE_SYSTEM_PROCESSOR}")
    endif()
    string(TOLOWER "${_wv2_arch_hint}" _wv2_arch_lower)
    if(_wv2_arch_lower MATCHES "arm64|aarch64")
        set(WEBVIEW2_ARCH "arm64")
    elseif(_wv2_arch_lower MATCHES "^(x86|win32|i[3-6]86)$")
        set(WEBVIEW2_ARCH "x86")
    else()
        set(WEBVIEW2_ARCH "x64")
    endif()
    set(WEBVIEW2_INCLUDE_DIR "${WEBVIEW2_SDK_DIR}/build/native/include")
    set(WEBVIEW2_LOADER_LIB "${WEBVIEW2_SDK_DIR}/build/native/${WEBVIEW2_ARCH}/WebView2Loader.dll.lib")
    set(WEBVIEW2_LOADER_DLL "${WEBVIEW2_SDK_DIR}/build/native/${WEBVIEW2_ARCH}/WebView2Loader.dll")

    list(APPEND SOURCE_FILES
        infrastructure/platform/macappintegration_stub.cpp
        presentation/dialogs/ssologinwebview/ssologinwebview_win.cpp
    )

    add_executable(${PROJECT_NAME} WIN32
        ${SOURCE_FILES}
        ${CMAKE_CURRENT_SOURCE_DIR}/resource/icon.rc
    )

    target_include_directories(${PROJECT_NAME} PRIVATE "${WEBVIEW2_INCLUDE_DIR}")
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${WEBVIEW2_LOADER_DLL}"
            "$<TARGET_FILE_DIR:${PROJECT_NAME}>/WebView2Loader.dll"
    )
    if(MSVC)
        target_compile_options(${PROJECT_NAME} PRIVATE
            $<$<OR:$<CONFIG:Release>,$<CONFIG:MinSizeRel>>:/Gw /Gy>
        )
        target_link_options(${PROJECT_NAME} PRIVATE
            $<$<OR:$<CONFIG:Release>,$<CONFIG:MinSizeRel>>:/OPT:REF /OPT:ICF>
        )
    endif()

    set(PLATFORM_LIBS wininet rasapi32 shell32 ole32 "${WEBVIEW2_LOADER_LIB}")
elseif(APPLE)
    message("Building for MacOS")
    enable_language(OBJCXX)

    list(APPEND SOURCE_FILES
        infrastructure/platform/macappintegration_mac.mm
        presentation/dialogs/ssologinwebview/ssologinwebview_mac.mm
    )
    set_source_files_properties(
        infrastructure/platform/macappintegration_mac.mm
        presentation/dialogs/ssologinwebview/ssologinwebview_mac.mm
        PROPERTIES COMPILE_FLAGS "-fobjc-arc"
    )
    set(PLATFORM_LIBS "-framework WebKit" "-framework Cocoa" "-framework UserNotifications")

    set(MACOSX_BUNDLE_ICON_FILE icon.icns)
    
    set(app_icon_macos ${CMAKE_CURRENT_SOURCE_DIR}/resource/icon.icns)
    set_source_files_properties(${app_icon_macos} PROPERTIES MACOSX_PACKAGE_LOCATION "Resources")

    add_executable(${PROJECT_NAME} MACOSX_BUNDLE
        ${SOURCE_FILES}
        ${app_icon_macos}
    )

    set_target_properties(${PROJECT_NAME}
        PROPERTIES
            MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/resource/Info.plist"
            MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJ_VER}"
            MACOSX_BUNDLE_BUNDLE_VERSION "${PROJ_VER}")
else()
    list(APPEND SOURCE_FILES
        infrastructure/platform/macappintegration_stub.cpp
    )

    add_executable(${PROJECT_NAME}
        ${SOURCE_FILES}
    )

    target_compile_options(${PROJECT_NAME} PRIVATE
        $<$<OR:$<CONFIG:Release>,$<CONFIG:MinSizeRel>>:-ffunction-sections -fdata-sections>
    )
    target_link_options(${PROJECT_NAME} PRIVATE
        $<$<OR:$<CONFIG:Release>,$<CONFIG:MinSizeRel>>:-Wl,--gc-sections -Wl,--as-needed>
    )

    install(
        TARGETS ${PROJECT_NAME}
        RUNTIME DESTINATION bin
    )
endif()

set(QAPPLICATION_CLASS QApplication CACHE STRING "Inheritance class for SingleApplication")

add_subdirectory(singleapplication)

target_link_libraries(${PROJECT_NAME}
        Qt::Core
        Qt::Concurrent
        Qt::Gui
        Qt::Widgets
        Qt::Network
        SingleApplication::SingleApplication
        ${PLATFORM_LIBS}
)
if(APPLE)
    target_link_options(${PROJECT_NAME} PRIVATE
        $<$<OR:$<CONFIG:Release>,$<CONFIG:MinSizeRel>>:-Wl,-dead_strip>
    )
elseif(NOT WIN32)
    target_link_libraries(${PROJECT_NAME} Qt::WebEngineWidgets Qt::WebChannel)
endif()

include(CTest)

if(BUILD_TESTING)
    add_executable(applicationlogger_test
        tests/applicationlogger_test.cpp
        application/applicationlogger.cpp
    )
    target_include_directories(applicationlogger_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(applicationlogger_test Qt::Core)
    add_test(NAME applicationlogger_test COMMAND applicationlogger_test)

    add_executable(applicationlogfile_test
        tests/applicationlogfile_test.cpp
        infrastructure/logging/applicationlogfile.cpp
    )
    target_include_directories(applicationlogfile_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(applicationlogfile_test Qt::Core)
    add_test(NAME applicationlogfile_test COMMAND applicationlogfile_test)

    add_executable(corecommandbuilder_test
        tests/corecommandbuilder_test.cpp
        infrastructure/coreprocess/corecommandbuilder.cpp
    )
    target_include_directories(corecommandbuilder_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(corecommandbuilder_test Qt::Core)
    add_test(NAME corecommandbuilder_test COMMAND corecommandbuilder_test)

    add_executable(coreoutputparser_test
        tests/coreoutputparser_test.cpp
        infrastructure/coreprocess/coreoutputparser.cpp
    )
    target_include_directories(coreoutputparser_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(coreoutputparser_test Qt::Core)
    add_test(NAME coreoutputparser_test COMMAND coreoutputparser_test)

    add_executable(coreoutputbuffer_test
        tests/coreoutputbuffer_test.cpp
        infrastructure/coreprocess/coreoutputbuffer.cpp
    )
    target_include_directories(coreoutputbuffer_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(coreoutputbuffer_test Qt::Core)
    add_test(NAME coreoutputbuffer_test COMMAND coreoutputbuffer_test)

    add_executable(coreprocessrunner_test
        tests/coreprocessrunner_test.cpp
        application/coreprocess.h
        infrastructure/coreprocess/coreprocessrunner.cpp
        infrastructure/coreprocess/corecommandbuilder.cpp
        infrastructure/coreprocess/consoleoutputdecoder.cpp
        infrastructure/coreprocess/coreoutputbuffer.cpp
        infrastructure/coreprocess/coreoutputparser.cpp
        infrastructure/platform/privileges.cpp
        infrastructure/storage/applicationpaths.cpp
    )
    target_include_directories(coreprocessrunner_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(coreprocessrunner_test Qt::Core)
    if(WIN32)
        target_link_libraries(coreprocessrunner_test shell32)
    endif()
    add_test(NAME coreprocessrunner_test COMMAND coreprocessrunner_test)

    add_executable(settingsprofileloader_test
        tests/settingsprofileloader_test.cpp
        infrastructure/settings/settingsprofileloader.cpp
    )
    target_include_directories(settingsprofileloader_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(settingsprofileloader_test Qt::Core)
    add_test(NAME settingsprofileloader_test COMMAND settingsprofileloader_test)

    add_executable(connectionsessionstate_test
        tests/connectionsessionstate_test.cpp
        core/connectionsessionstate.cpp
    )
    target_include_directories(connectionsessionstate_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(connectionsessionstate_test Qt::Core)
    add_test(NAME connectionsessionstate_test COMMAND connectionsessionstate_test)

    add_executable(connectionsession_test
        tests/connectionsession_test.cpp
        application/coreprocess.h
        application/connectionsession.cpp
        core/connectionsessionstate.cpp
    )
    target_include_directories(connectionsession_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(connectionsession_test Qt::Core)
    add_test(NAME connectionsession_test COMMAND connectionsession_test)

    add_executable(systemproxysession_test
        tests/systemproxysession_test.cpp
        application/systemproxysession.cpp
    )
    target_include_directories(systemproxysession_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(systemproxysession_test Qt::Core Qt::Concurrent)
    add_test(NAME systemproxysession_test COMMAND systemproxysession_test)

    add_executable(updatechecker_test
        tests/updatechecker_test.cpp
        infrastructure/update/updatechecker.cpp
        infrastructure/coreprocess/coreexecutable.cpp
    )
    target_include_directories(updatechecker_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(updatechecker_test Qt::Core Qt::Gui Qt::Widgets Qt::Network)
    add_test(NAME updatechecker_test COMMAND updatechecker_test)

    add_executable(appupdater_test
        tests/appupdater_test.cpp
        infrastructure/update/appupdater.cpp
        infrastructure/update/updatechecker.cpp
        infrastructure/coreprocess/coreexecutable.cpp
    )
    target_include_directories(appupdater_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(appupdater_test Qt::Core Qt::Gui Qt::Widgets Qt::Network Qt::Concurrent)
    add_test(NAME appupdater_test COMMAND appupdater_test)

    add_executable(settingsmigrator_test
        tests/settingsmigrator_test.cpp
        application/settingsmigrator.cpp
        application/defaultsettings.cpp
    )
    target_include_directories(settingsmigrator_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(settingsmigrator_test Qt::Core)
    add_test(NAME settingsmigrator_test COMMAND settingsmigrator_test)

    add_executable(profileservice_test
        tests/profileservice_test.cpp
        application/profileservice.cpp
        application/defaultsettings.cpp
        core/connectionconflict.cpp
    )
    target_include_directories(profileservice_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(profileservice_test Qt::Core)
    add_test(NAME profileservice_test COMMAND profileservice_test)

    add_executable(connectionconflict_test
        tests/connectionconflict_test.cpp
        core/connectionconflict.cpp
    )
    target_include_directories(connectionconflict_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(connectionconflict_test Qt::Core)
    add_test(NAME connectionconflict_test COMMAND connectionconflict_test)

    add_executable(connectionmanager_test
        tests/connectionmanager_test.cpp
        application/coreprocess.h
        application/connectionmanager.cpp
        application/connectionsession.cpp
        core/connectionconflict.cpp
        core/connectionsessionstate.cpp
    )
    target_include_directories(connectionmanager_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(connectionmanager_test Qt::Core)
    add_test(NAME connectionmanager_test COMMAND connectionmanager_test)

    add_executable(profilemanager_test
        tests/profilemanager_test.cpp
        infrastructure/settings/profilemanager.cpp
    )
    target_include_directories(profilemanager_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(profilemanager_test Qt::Core)
    add_test(NAME profilemanager_test COMMAND profilemanager_test)

    add_executable(configurationguidedialog_test
        tests/configurationguidedialog_test.cpp
        presentation/dialogs/configurationguidedialog/configurationguidedialog.cpp
        presentation/dialogs/authinfowindow/authinfowindow.cpp
        infrastructure/coreprocess/consoleoutputdecoder.cpp
        infrastructure/coreprocess/coreexecutable.cpp
    )
    target_include_directories(configurationguidedialog_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(configurationguidedialog_test
        Qt::Core
        Qt::Gui
        Qt::Widgets
    )
    add_test(NAME configurationguidedialog_test COMMAND configurationguidedialog_test)
    set_tests_properties(configurationguidedialog_test PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )

    add_executable(graphcaptchawindow_test
        tests/graphcaptchawindow_test.cpp
        presentation/dialogs/graphcaptchawindow/graphcaptchawindow.cpp
        presentation/dialogs/graphcaptchawindow/captchacanvas.cpp
    )
    target_include_directories(graphcaptchawindow_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(graphcaptchawindow_test Qt::Core Qt::Gui Qt::Widgets)
    add_test(NAME graphcaptchawindow_test COMMAND graphcaptchawindow_test)
    set_tests_properties(graphcaptchawindow_test PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )

    set(AUTH_DIALOG_COORDINATOR_TEST_SOURCES
        tests/authdialogcoordinator_test.cpp
        presentation/coordinators/authdialogcoordinator.cpp
        presentation/presentationhelpers.cpp
        presentation/dialogs/loginwindow/loginwindow.cpp
        presentation/dialogs/sudowindow/sudowindow.cpp
        presentation/dialogs/graphcaptchawindow/graphcaptchawindow.cpp
        presentation/dialogs/graphcaptchawindow/captchacanvas.cpp
        presentation/dialogs/ssologinwebview/ssologinwebview.cpp
    )
    if(APPLE)
        list(APPEND AUTH_DIALOG_COORDINATOR_TEST_SOURCES
            infrastructure/platform/macappintegration_mac.mm
            presentation/dialogs/ssologinwebview/ssologinwebview_mac.mm
        )
    elseif(WIN32)
        list(APPEND AUTH_DIALOG_COORDINATOR_TEST_SOURCES
            infrastructure/platform/macappintegration_stub.cpp
            presentation/dialogs/ssologinwebview/ssologinwebview_win.cpp
        )
    else()
        list(APPEND AUTH_DIALOG_COORDINATOR_TEST_SOURCES
            infrastructure/platform/macappintegration_stub.cpp
        )
    endif()
    add_executable(authdialogcoordinator_test ${AUTH_DIALOG_COORDINATOR_TEST_SOURCES})
    target_include_directories(authdialogcoordinator_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(authdialogcoordinator_test Qt::Core Qt::Gui Qt::Widgets)
    if(APPLE)
        target_link_libraries(authdialogcoordinator_test "-framework WebKit" "-framework Cocoa" "-framework UserNotifications")
    elseif(WIN32)
        target_include_directories(authdialogcoordinator_test PRIVATE "${WEBVIEW2_INCLUDE_DIR}")
        target_link_libraries(authdialogcoordinator_test ole32 "${WEBVIEW2_LOADER_LIB}")
        add_custom_command(TARGET authdialogcoordinator_test POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${WEBVIEW2_LOADER_DLL}"
                "$<TARGET_FILE_DIR:authdialogcoordinator_test>/WebView2Loader.dll"
        )
    else()
        target_link_libraries(authdialogcoordinator_test Qt::WebEngineWidgets Qt::WebChannel)
    endif()
    add_test(NAME authdialogcoordinator_test COMMAND authdialogcoordinator_test)
    set_tests_properties(authdialogcoordinator_test PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )

    add_executable(windowshortcutfilter_test
        tests/windowshortcutfilter_test.cpp
        presentation/platform/windowshortcutfilter.cpp
    )
    target_include_directories(windowshortcutfilter_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(windowshortcutfilter_test Qt::Core Qt::Gui Qt::Widgets)
    add_test(NAME windowshortcutfilter_test COMMAND windowshortcutfilter_test)
    set_tests_properties(windowshortcutfilter_test PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )

    set(SETTINGWINDOW_TEST_SOURCES
        tests/settingwindow_test.cpp
        presentation/dialogs/appsettingswindow/appsettingswindow.cpp
        presentation/dialogs/settingwindow/settingwindow.cpp
        presentation/dialogs/extrasettingwindow/extrasettingwindow.cpp
        presentation/dialogs/authinfowindow/authinfowindow.cpp
        presentation/widgets/toggleswitch.cpp
        presentation/presentationhelpers.cpp
        application/defaultsettings.cpp
        application/profilebackup.cpp
        application/profileservice.cpp
        core/connectionconflict.cpp
        infrastructure/settings/profilemanager.cpp
        infrastructure/platform/autostart.cpp
        infrastructure/storage/applicationpaths.cpp
        infrastructure/coreprocess/consoleoutputdecoder.cpp
        infrastructure/coreprocess/coreexecutable.cpp
        application/settingsmigrator.cpp
        resource.qrc
    )
    if(APPLE)
        list(APPEND SETTINGWINDOW_TEST_SOURCES
            infrastructure/platform/macappintegration_mac.mm
        )
    else()
        list(APPEND SETTINGWINDOW_TEST_SOURCES
            infrastructure/platform/macappintegration_stub.cpp
        )
    endif()
    add_executable(settingwindow_test ${SETTINGWINDOW_TEST_SOURCES})
    target_include_directories(settingwindow_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(settingwindow_test Qt::Core Qt::Gui Qt::Widgets Qt::Network)
    if(APPLE)
        target_link_libraries(settingwindow_test "-framework Cocoa" "-framework UserNotifications")
    endif()
    add_test(NAME settingwindow_test COMMAND settingwindow_test)
    set_tests_properties(settingwindow_test PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )

    add_executable(profilecardwidget_test
        tests/profilecardwidget_test.cpp
        presentation/main/profilecardwidget.cpp
        resource.qrc
    )
    target_include_directories(profilecardwidget_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(profilecardwidget_test Qt::Core Qt::Gui Qt::Widgets)
    add_test(NAME profilecardwidget_test COMMAND profilecardwidget_test)
    set_tests_properties(profilecardwidget_test PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )

    add_executable(profilebackup_test
        tests/profilebackup_test.cpp
        application/profilebackup.cpp
        application/settingsmigrator.cpp
        application/defaultsettings.cpp
    )
    target_include_directories(profilebackup_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(profilebackup_test Qt::Core)
    add_test(NAME profilebackup_test COMMAND profilebackup_test)

    set(UNIFIED_TITLEBAR_TEST_SOURCES
        tests/unifiedtitlebar_test.cpp
    )
    if(APPLE)
        list(APPEND UNIFIED_TITLEBAR_TEST_SOURCES
            infrastructure/platform/macappintegration_mac.mm
        )
    else()
        list(APPEND UNIFIED_TITLEBAR_TEST_SOURCES
            infrastructure/platform/macappintegration_stub.cpp
        )
    endif()
    add_executable(unifiedtitlebar_test ${UNIFIED_TITLEBAR_TEST_SOURCES})
    target_include_directories(unifiedtitlebar_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(unifiedtitlebar_test Qt::Core Qt::Gui Qt::Widgets)
    if(APPLE)
        target_link_libraries(unifiedtitlebar_test "-framework Cocoa" "-framework UserNotifications")
    endif()
    add_test(NAME unifiedtitlebar_test COMMAND unifiedtitlebar_test)
    set_tests_properties(unifiedtitlebar_test PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
endif()
