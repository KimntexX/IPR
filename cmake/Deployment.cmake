# Public payloads never copy local profiles or audited calibration files.
if(IPR_DEPLOY_MODE STREQUAL "standalone")
    if(WIN32)
        # Leave out what IPR never loads: the PDF image plugin (with Qt PDF) and the QML
        # debugger plugins (with Qt Quick 3D's profiler); licenses/README.md lists the rest.
        qt_generate_deploy_qml_app_script(TARGET appIPR OUTPUT_SCRIPT ipr_deploy
            DEPLOY_TOOL_OPTIONS --include-plugins qoffscreen --exclude-plugins qpdf
                                --skip-plugin-types qmltooling --no-compiler-runtime)
        # Windows does not ship the Visual C++ runtime that IPR, Qt and ONNX Runtime import:
        # its DLLs go beside appIPR.exe (app-local), from the compiler's own redistributable
        # folder, so that the archive starts without an installer. scripts/ci.py checks it.
        if(MSVC)
            set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION "${CMAKE_INSTALL_BINDIR}")
            include(InstallRequiredSystemLibraries)
            if(NOT CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS)
                message(FATAL_ERROR "The Visual C++ redistributable DLLs were not found for the standalone package")
            endif()
        endif()
    elseif(NOT APPLE)
        # The generator ships with the development archives only.
        set(ipr_deploy_tools "")
        if(IPR_BUILD_TOOLS)
            set(ipr_deploy_tools "ADDITIONAL_EXECUTABLES \"${CMAKE_INSTALL_BINDIR}/$<TARGET_FILE_NAME:iprGenerateTests>\"")
        endif()
        # The headless platform, as on Windows (--include-plugins qoffscreen):
        # the package's smoke test and command-line runs need it. "plugins" is
        # Qt's default QT_DEPLOY_PLUGINS_DIR on Linux.
        if(NOT TARGET Qt6::QOffscreenIntegrationPlugin)
            message(FATAL_ERROR "The standalone Linux package needs Qt's offscreen platform plugin")
        endif()
        install(FILES "$<TARGET_FILE:Qt6::QOffscreenIntegrationPlugin>" DESTINATION plugins/platforms)
        # CONTENT is expanded twice: \\\${...} reaches the deploy script as ${...}.
        qt_generate_deploy_script(TARGET appIPR OUTPUT_SCRIPT ipr_deploy CONTENT "
            qt_deploy_qml_imports(TARGET appIPR PLUGINS_FOUND ipr_qml_plugins)
            qt_deploy_runtime_dependencies(
                EXECUTABLE \"$<TARGET_FILE:appIPR>\"
                ${ipr_deploy_tools}
                ADDITIONAL_MODULES \\\${ipr_qml_plugins} \"$<TARGET_FILE:Qt6::QOffscreenIntegrationPlugin>\"
                GENERATE_QT_CONF
                PRE_EXCLUDE_REGEXES \"^ld-linux\" \"^lib(c|m|dl|rt|pthread|resolv)\\.so\"
                POST_EXCLUDE_REGEXES \"/ld-linux[^/]*$\" \"/lib(c|m|dl|rt|pthread|resolv)\\.so[^/]*$\"
            )")
    endif()
    if(NOT APPLE)
        install(SCRIPT "${ipr_deploy}")
    endif()
    # macOS is deployed once by scripts/ci.py, with the generator (when built)
    # and the QML sources included, then its bundle is checked and signed.
endif()
