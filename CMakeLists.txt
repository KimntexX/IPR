cmake_minimum_required(VERSION 3.21)

set(IPR_RELEASE_VERSION "0.1.0" CACHE STRING "Numeric release version")
project(IPR VERSION "${IPR_RELEASE_VERSION}")
set(IPR_RELEASE_LABEL "" CACHE STRING "Release label of a published build; empty: the Git description, read at each build")
set(IPR_DEPLOY_MODE "system" CACHE STRING "system or standalone runtime")
set_property(CACHE IPR_DEPLOY_MODE PROPERTY STRINGS system standalone)
if(NOT IPR_DEPLOY_MODE MATCHES "^(system|standalone)$")
    message(FATAL_ERROR "IPR_DEPLOY_MODE must be system or standalone")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(IPR_ENABLE_LIBRAW "Enable CR2/CR3/DNG decoding through LibRaw" ON)
option(IPR_BUILD_RAW_BENCHMARK "Build the command-line RAW loading benchmark" OFF)
# Analysis tools (test image generator, in-memory render server): development
# only. The production profile builds IPR with them and the tests OFF.
option(IPR_BUILD_TOOLS "Build the analysis tools of src/tools" ON)

# The memory checks of the CI (scripts/ci_memory.py): every access and every undefined operation
# is watched, and a fault stops the program. Never for a package.
set(IPR_SANITIZERS "" CACHE STRING "Sanitizers to build with, for example address,undefined")
if(IPR_SANITIZERS)
    if(MSVC)
        if(NOT IPR_SANITIZERS STREQUAL "address")
            message(FATAL_ERROR "MSVC has the address sanitizer only: IPR_SANITIZERS=address")
        endif()
        add_compile_options(/fsanitize=address)
        string(REPLACE "/RTC1" "" CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")   # the two exclude each other
    else()
        add_compile_options(-fsanitize=${IPR_SANITIZERS} -fno-omit-frame-pointer -fno-sanitize-recover=all)
        add_link_options(-fsanitize=${IPR_SANITIZERS})
        # The bounds of the standard containers too.
        add_compile_definitions(_GLIBCXX_ASSERTIONS)
    endif()
endif()

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Network Quick Concurrent LinguistTools)
find_package(TIFF REQUIRED)
# The texts are written in French; English is a translation (P5, issue #37).
qt_standard_project_setup(I18N_SOURCE_LANGUAGE fr I18N_TRANSLATED_LANGUAGES en)

set(IPR_SOURCE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/src")
set(IPR_INCLUDE_DIRECTORIES
    "${IPR_SOURCE_ROOT}/app"
    "${IPR_SOURCE_ROOT}/cache"
    "${IPR_SOURCE_ROOT}/carousel"
    "${IPR_SOURCE_ROOT}/core"
    "${IPR_SOURCE_ROOT}/editor"
    "${IPR_SOURCE_ROOT}/profiles"
    "${IPR_SOURCE_ROOT}/providers"
    "${IPR_SOURCE_ROOT}/raw"
    "${IPR_SOURCE_ROOT}/remote"
    "${IPR_SOURCE_ROOT}/storage"
    "${IPR_SOURCE_ROOT}/stack"
    "${IPR_SOURCE_ROOT}/hdr"
    "${IPR_SOURCE_ROOT}/detect"
    "${IPR_SOURCE_ROOT}/panorama"
    "${IPR_SOURCE_ROOT}/tasks"
)

set(IPR_ENGINE_SOURCES
    src/app/UiPreferences.h
    src/app/UiPreferences.cpp
    src/app/MonitorProfiles.h
    src/app/MonitorProfiles.cpp
    src/app/DisplayColorManager.h
    src/app/DisplayColorManager.cpp
    src/app/SignatureLibrary.h
    src/app/SignatureLibrary.cpp
    src/remote/CredentialStore.cpp
    src/remote/ExportDestinations.cpp
    src/remote/IprDestination.cpp
    src/remote/IprProtocol.cpp
    src/remote/RemoteService.cpp
    src/storage/StorageLocation.h
    src/storage/StorageLocation.cpp
    src/app/ApplicationInfo.h
    src/app/ApplicationInfo.cpp
    src/app/ApplicationLog.h
    src/app/ApplicationLog.cpp
    src/app/InstalledComponents.h
    src/app/InstalledComponents.cpp
    src/app/UpdateCheck.h
    src/app/UpdateCheck.cpp
    src/app/Language.h
    src/app/Language.cpp
    src/cache/DecodedImageCache.h
    src/cache/DecodedImageCache.cpp
    src/cache/SystemMemory.h
    src/cache/SystemMemory.cpp
    src/cache/ImageCacheController.h
    src/cache/ImageCacheController.cpp
    src/cache/RenderStageCache.h
    src/cache/RenderStageCache.cpp
    src/tasks/TaskRunner.h
    src/tasks/TaskRunner.cpp
    src/core/UserMessage.h
    src/core/UserMessage.cpp
    src/core/ColorPipeline.h
    src/core/ImageMetadata.h
    src/core/ImageImporter.h
    src/core/ImageImporter.cpp
    src/core/ImageExporter.h
    src/core/ImageExporter.cpp
    src/core/ColorLabel.h
    src/core/ColorLabel.cpp
    src/core/EditRecipe.h
    src/core/Exposure.h
    src/core/Exposure.cpp
    src/core/LocalAdjustments.h
    src/core/LocalAdjustments.cpp
    src/core/MaskAssets.h
    src/core/MaskAssets.cpp
    src/core/LocalValues.h
    src/core/LocalValues.cpp
    src/core/RecipeCodec.h
    src/core/PhotoSignature.h
    src/core/PhotoSignature.cpp
    src/core/RecipeCodec.cpp
    src/core/EditHistory.h
    src/core/EditHistory.cpp
    src/core/Sidecar.h
    src/core/Sidecar.cpp
    src/core/Preset.h
    src/core/Preset.cpp
    src/core/PresetFormats.h
    src/core/PresetFormats.cpp
    src/core/WorkingColorSpace.h
    src/core/ImageMath.h
    src/core/ColorPipeline.cpp
    src/core/GamutMapping.h
    src/core/GamutMapping.cpp
    src/core/DisplayColor.h
    src/core/DisplayColor.cpp
    src/core/ColorMixer.h
    src/core/ColorMixer.cpp
    src/core/ColorMixerModel.h
    src/core/PointColor.h
    src/core/PointColor.cpp
    src/core/DetailProcessing.h
    src/core/DetailProcessing.cpp
    src/core/Geometry.h
    src/core/Geometry.cpp
    src/core/Dehaze.h
    src/core/Dehaze.cpp
    src/core/Grain.h
    src/core/Grain.cpp
    src/core/LocalContrast.h
    src/core/LocalContrast.cpp
    src/core/ColorAdjustments.h
    src/core/ColorAdjustments.cpp
    src/core/ColorGrading.h
    src/core/ColorGrading.cpp
    src/detect/LineDetection.h
    src/detect/LineDetection.cpp
    src/detect/GuideRefinement.h
    src/detect/GuideRefinement.cpp
    src/core/MaskRaster.h
    src/core/MaskRaster.cpp
    src/editor/MaskRefinement.h
    src/editor/MaskRefinement.cpp
    src/editor/ObjectSelection.h
    src/editor/ObjectSelection.cpp
    src/detect/Straightening.h
    src/detect/Straightening.cpp
    src/stack/FrameSpool.h
    src/stack/FrameSpool.cpp
    src/core/Retouch.h
    src/core/Retouch.cpp
    src/carousel/CarouselProject.h
    src/carousel/CarouselProject.cpp
    src/carousel/CarouselLayout.h
    src/carousel/CarouselLayout.cpp
    src/carousel/CarouselRender.h
    src/carousel/CarouselRender.cpp
    src/carousel/CarouselSession.h
    src/carousel/CarouselSession.cpp
    src/panorama/PanoramaFeatures.h
    src/panorama/PanoramaFeatures.cpp
    src/panorama/PanoramaGeometry.h
    src/panorama/PanoramaGeometry.cpp
    src/panorama/PanoramaBlend.h
    src/panorama/PanoramaBlend.cpp
    src/panorama/PanoramaFill.h
    src/panorama/PanoramaFill.cpp
    src/panorama/PanoramaJob.h
    src/panorama/PanoramaJob.cpp
    src/stack/StackAlignment.h
    src/stack/StackAlignment.cpp
    src/stack/StackMerge.h
    src/stack/StackMerge.cpp
    src/stack/StackTurbulence.h
    src/stack/StackTurbulence.cpp
    src/stack/StackJob.h
    src/stack/StackJob.cpp
    src/hdr/HdrMerge.h
    src/hdr/HdrMerge.cpp
    src/hdr/HdrJob.h
    src/hdr/HdrJob.cpp
    src/stack/StackSession.h
    src/stack/StackSession.cpp
    src/raw/CameraDng.h
    src/raw/CameraDng.cpp
    src/raw/CanonMakernotes.h
    src/raw/CanonMakernotes.cpp
    src/raw/ExifFocalPlane.h
    src/raw/ExifFocalPlane.cpp
    src/core/PerceptualColour.h
    src/core/PerceptualColour.cpp
    src/core/Contrast.h
    src/core/Contrast.cpp
    src/core/Histogram.h
    src/core/Histogram.cpp
    src/core/ToneCurve.h
    src/core/ToneCurve.cpp
    src/core/ToneRecovery.h
    src/core/ToneRecovery.cpp
    src/core/ToneRecoveryHighlights.h
    src/core/ToneRecoveryModel.h
    src/core/ToneStatistics.h
    src/core/ToneStatistics.cpp
    src/core/Vibrance.h
    src/core/Vibrance.cpp
    src/core/VibranceModel.h
    src/editor/imageeditor.h
    src/editor/imageeditor.cpp
    src/editor/NeuralDevelopment.h
    src/editor/NeuralDevelopment.cpp
    src/editor/SegmentationModel.h
    src/editor/SegmentationModel.cpp
    src/editor/LensSourceService.h
    src/editor/LensSourceService.cpp
    src/editor/NoiseQualificationService.h
    src/editor/NoiseQualificationService.cpp
    src/editor/AdjustmentTable.h
    src/editor/AdjustmentTable.cpp
    src/editor/FileDuplication.h
    src/editor/FileDuplication.cpp
    src/editor/BuiltinPresets.h
    src/editor/BuiltinPresets.cpp
    src/editor/PresetLibrary.h
    src/editor/PresetLibrary.cpp
    src/editor/EditSession.h
    src/editor/EditSession.cpp
    src/editor/ExportService.h
    src/editor/GeometryControls.h
    src/editor/GeometryControls.cpp
    src/editor/ImageLoading.h
    src/editor/ImageLoading.cpp
    src/editor/MaskControls.h
    src/editor/MaskControls.cpp
    src/editor/PanelHost.h
    src/editor/BeforeDevelopment.h
    src/editor/BeforeDevelopment.cpp
    src/editor/DetailView.h
    src/editor/DetailView.cpp
    src/editor/ImageListModel.h
    src/editor/ImageListModel.cpp
    src/editor/ImageFilterModel.h
    src/editor/ImageFilterModel.cpp
    src/editor/FilmstripAnnotations.h
    src/editor/FilmstripAnnotations.cpp
    src/editor/ImageToolHost.h
    src/editor/MaskRefiner.h
    src/editor/MaskRefiner.cpp
    src/editor/ObjectPicker.h
    src/editor/ObjectPicker.cpp
    src/editor/PhotoInfo.h
    src/editor/PhotoInfo.cpp
    src/editor/Prefetcher.h
    src/editor/Prefetcher.cpp
    src/editor/PreviewAhead.h
    src/editor/PreviewAhead.cpp
    src/editor/RetouchControls.h
    src/editor/RetouchControls.cpp
    src/editor/ExportService.cpp
    src/editor/RawSelection.h
    src/editor/RawSelection.cpp
    src/editor/RenderChain.h
    src/editor/RenderJobs.h
    src/editor/RenderJobs.cpp
    src/editor/RenderChain.cpp
    src/editor/DetailTiles.h
    src/editor/DetailTiles.cpp
    src/profiles/AutoWhiteBalance.h
    src/profiles/AutoWhiteBalance.cpp
    src/profiles/CameraProfileEngine.h
    src/profiles/CameraProfileEngine.cpp
    src/profiles/CameraProfileLibrary.h
    src/profiles/CameraProfileLibrary.cpp
    src/profiles/LensSource.h
    src/profiles/LensSource.cpp
    src/profiles/LensfunDatabase.h
    src/profiles/LensfunDatabase.cpp
    src/profiles/LensfunCalibration.h
    src/profiles/LensfunCalibration.cpp
    src/profiles/LensfunProfiles.h
    src/profiles/LensfunProfiles.cpp
    src/profiles/PreparedProfileCache.h
    src/profiles/PreparedProfileCache.cpp
    src/providers/imageprovider.h
    src/providers/imageprovider.cpp
    src/providers/ThumbnailProvider.h
    src/providers/ThumbnailProvider.cpp
    src/providers/GradingWheelProvider.h
    src/providers/GradingWheelProvider.cpp
    src/raw/Demosaic.h
    src/raw/Demosaic.cpp
    src/raw/RawBlackLevelEstimator.h
    src/raw/RawBlackLevelEstimator.cpp
    src/raw/RawDecoder.h
    src/raw/RawDecoder.cpp
    src/raw/RawInput.h
    src/raw/RawInput.cpp
    src/raw/LibRawInput.h
    src/raw/LibRawInput.cpp
    src/raw/RawDevelopment.h
    src/raw/RawDevelopment.cpp
    src/raw/CameraDenoise.h
    src/raw/CameraDenoise.cpp
    src/raw/RawNormalization.h
    src/raw/RawNormalization.cpp
    src/raw/CameraCharacterization.h
    src/raw/CameraCharacterization.cpp
    src/raw/NoiseLaw.h
    src/raw/NoiseLaw.cpp
    src/raw/NoiseQualification.h
    src/raw/NoiseQualification.cpp
    src/raw/NoiseReport.h
    src/raw/NoiseReport.cpp
    src/raw/NoisePairMeasure.h
    src/raw/NoisePairMeasure.cpp
    src/raw/NoiseProfiles.h
    src/raw/NoiseProfiles.cpp
    src/raw/NoiseSession.h
    src/raw/NoiseSession.cpp
    src/raw/NoiseAssistant.h
    src/raw/NoiseAssistant.cpp
    src/raw/CfaNoiseStage.h
    src/raw/CfaNoiseStage.cpp
    src/raw/NeuralCfa.h
    src/raw/NeuralCfa.cpp
    src/raw/CameraSignal.h
    src/raw/CameraSignal.cpp
)

set(IPR_QML_FILES
    src/qml/Main.qml
    src/qml/ApplicationActions.qml
    src/qml/AboutDialog.qml
    src/qml/UpdateDialog.qml
    src/qml/StandardDialog.qml
    src/qml/PresetPicker.qml
    src/qml/PresetCreateDialog.qml
    src/qml/PresetsDialog.qml
    src/qml/LicencesDialog.qml
    src/qml/AiActivityPopup.qml
    src/qml/HelpTip.qml
    src/qml/PhotoContextMenu.qml
    src/qml/CarouselWindow.qml
    src/qml/ActionMenuItem.qml
    src/qml/ImageViewport.qml
    src/qml/HistogramModule.qml
    src/qml/Setting.qml
    src/qml/RawDevelopmentModule.qml
    src/qml/BackendCheckBox.qml
    src/qml/OpticsModule.qml
    src/qml/ColorLabelPalette.qml
    src/qml/FilmstripFilterBar.qml
    src/qml/FilmstripNavigation.qml
    src/qml/ChevronIcon.qml
        src/qml/ProcessingStatus.qml
        src/qml/PanelResizeHandle.qml
        src/qml/ExportReviewDialog.qml
    src/qml/RawCalibrationModule.qml
    src/qml/PreferencesDialog.qml
    src/qml/ShortcutsPreferencesPane.qml
    src/qml/NoiseQualificationDialog.qml
    src/qml/PreferenceButton.qml
    src/qml/CommandErrorPopup.qml
    src/qml/PreferenceCheckBox.qml
    src/qml/PreferenceSpinBox.qml
    src/qml/PreferenceComboBox.qml
    src/qml/PreferenceTextField.qml
    src/qml/ColorPickerDialog.qml
    src/qml/PreferenceScrollView.qml
    src/qml/InterfacePreferencesPane.qml
    src/qml/AppearancePreferencesPane.qml
    src/qml/ImageBackgroundOptions.qml
    src/qml/ImageCanvasBackground.qml
    src/qml/AdvancedRawPreferencesPane.qml
    src/qml/OpticsPreferencesPane.qml
    src/qml/DisplayPreferencesPane.qml
    src/qml/CameraProfilesDialog.qml
    src/qml/InterfacePaletteSelector.qml
    src/qml/AppMenu.qml
    src/qml/HistoryModule.qml
    src/qml/GeometryPanel.qml
    src/qml/AssemblePanel.qml
    src/qml/RetouchPanel.qml
    src/qml/MasksPanel.qml
    src/qml/MaskOverlay.qml
    src/qml/GuideClickList.qml
    src/qml/CropOverlay.qml
    src/qml/PanelTabBar.qml
    src/qml/PanelScrollBar.qml
    src/qml/SettingsSection.qml
    src/qml/AdjustmentControl.qml
    src/qml/CurveChannelButton.qml
    src/qml/ToneCurveModule.qml
    src/qml/ColorMixerModule.qml
    src/qml/ColorGradingModule.qml
    src/qml/PointColorModule.qml
    src/qml/SectionNote.qml
    src/qml/ImageInfoPanel.qml
    src/qml/ThumbnailRibbon.qml
    src/qml/DriveExportDialog.qml
    src/qml/ExportAccountsDialog.qml
    src/qml/SignatureApplyDialog.qml
    src/qml/SignatureDialog.qml
    src/qml/SignatureOverlay.qml
)

# The module keeps its public QML type names and qrc URLs stable while the
# sources live under src/qml.
foreach(qml_file IN LISTS IPR_QML_FILES)
    get_filename_component(qml_alias "${qml_file}" NAME)
    set_source_files_properties("${qml_file}" PROPERTIES QT_RESOURCE_ALIAS "${qml_alias}")
endforeach()

# The image layer: standard C++ only, no Qt (roadmap-couche-image-sans-opencv.md).
find_package(Threads REQUIRED)
add_library(iprImage STATIC src/image/Types.h src/image/Image.h src/image/Image.cpp
    src/image/Parallel.h src/image/Parallel.cpp src/image/Filters.h src/image/Filters.cpp
    src/image/Resize.h src/image/Resize.cpp src/image/Warp.h src/image/Warp.cpp src/image/Arrange.h src/image/Arrange.cpp
    src/image/Neighbourhood.h src/image/Neighbourhood.cpp src/image/Pixels.h src/image/Pixels.cpp
    src/image/Analysis.h src/image/Analysis.cpp src/image/Random.h src/image/HalfFloat.h src/image/HalfFloat.cpp)
target_include_directories(iprImage PUBLIC src/image)
target_link_libraries(iprImage PUBLIC Threads::Threads)
set_target_properties(iprImage PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

include(CTest)

# Optional neural RAW denoising (preferences, off by default): the module always builds and
# reports itself unavailable without IPR_ENABLE_ONNX_RUNTIME; see src/neural/README.md.
add_subdirectory(src/neural)

add_library(iprEngine STATIC ${IPR_ENGINE_SOURCES})
qt_add_resources(iprEngine ipr_ui_defaults
    PREFIX "/"
    FILES config/ipr-ui.ini config/raw-normalization.json config/noise-laws.json config/lensfun-database.json packaging/neural-model.json
          packaging/segmentation-model.json services/drive-photo.json
)
target_include_directories(iprEngine PUBLIC ${IPR_INCLUDE_DIRECTORIES})
target_link_libraries(iprEngine
    PUBLIC
        iprImage
        Qt6::Core
        Qt6::Gui
        Qt6::Network
        Qt6::Quick
        Qt6::Concurrent
        TIFF::TIFF
        iprNeural
)

if(WIN32)
    # Gdi32 and User32: the monitors' ICC profiles and their colour mode (#94).
    target_link_libraries(iprEngine PRIVATE Advapi32 Gdi32 User32)
elseif(APPLE)
    find_library(IPR_SECURITY_FRAMEWORK Security REQUIRED)
    find_library(IPR_COREFOUNDATION_FRAMEWORK CoreFoundation REQUIRED)
    find_library(IPR_APPLICATIONSERVICES_FRAMEWORK ApplicationServices REQUIRED)
    target_link_libraries(iprEngine PRIVATE ${IPR_SECURITY_FRAMEWORK} ${IPR_COREFOUNDATION_FRAMEWORK}
                                            ${IPR_APPLICATIONSERVICES_FRAMEWORK})
elseif(UNIX)
    # colord, over D-Bus, gives each monitor's ICC profile (#94).
    find_package(Qt6 REQUIRED COMPONENTS DBus)
    target_link_libraries(iprEngine PRIVATE Qt6::DBus)
    target_compile_definitions(iprEngine PRIVATE IPR_WITH_COLORD=1)
    # The Secret Service (or its Flatpak portal) keeps the drives' tokens.
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(IPR_LIBSECRET REQUIRED IMPORTED_TARGET libsecret-1)
    target_sources(iprEngine PRIVATE src/remote/LinuxSecret.h src/remote/LinuxSecret.cpp)
    target_link_libraries(iprEngine PRIVATE PkgConfig::IPR_LIBSECRET)
endif()

if(IPR_ENABLE_LIBRAW)
    find_path(LIBRAW_INCLUDE_DIR
        NAMES libraw/libraw.h libraw.h
    )
    find_library(LIBRAW_LIBRARY
        NAMES raw libraw
    )

    if(LIBRAW_INCLUDE_DIR AND LIBRAW_LIBRARY)
        # The version the decoding was validated with (Windows, vcpkg). A package shipping
        # another one decodes differently: Ubuntu's 0.21.2 reads wrong CR3 black levels (#96).
        set(IPR_LIBRAW_VALIDATED_VERSION "0.22.3")
        file(GLOB IPR_LIBRAW_VERSION_HEADER "${LIBRAW_INCLUDE_DIR}/libraw/libraw_version.h" "${LIBRAW_INCLUDE_DIR}/libraw_version.h")
        set(IPR_LIBRAW_VERSION "unknown")
        if(IPR_LIBRAW_VERSION_HEADER)
            list(GET IPR_LIBRAW_VERSION_HEADER 0 IPR_LIBRAW_VERSION_HEADER)
            file(STRINGS "${IPR_LIBRAW_VERSION_HEADER}" IPR_LIBRAW_VERSION_LINES
                 REGEX "^#define LIBRAW_(MAJOR|MINOR|PATCH)_VERSION[ \t]+[0-9]+")
            foreach(part MAJOR MINOR PATCH)
                string(REGEX REPLACE ".*#define LIBRAW_${part}_VERSION[ \t]+([0-9]+).*" "\\1" IPR_LIBRAW_${part}
                       "${IPR_LIBRAW_VERSION_LINES}")
            endforeach()
            set(IPR_LIBRAW_VERSION "${IPR_LIBRAW_MAJOR}.${IPR_LIBRAW_MINOR}.${IPR_LIBRAW_PATCH}")
        endif()
        if(NOT IPR_LIBRAW_VERSION STREQUAL IPR_LIBRAW_VALIDATED_VERSION)
            if(IPR_DEPLOY_MODE STREQUAL "standalone" AND NOT APPLE)
                message(FATAL_ERROR "LibRaw ${IPR_LIBRAW_VERSION} found, but a standalone package ships the validated "
                                    "${IPR_LIBRAW_VALIDATED_VERSION}: on Linux, build it with scripts/build_libraw.py")
            endif()
            message(WARNING "LibRaw ${IPR_LIBRAW_VERSION} found; the decoding is validated with ${IPR_LIBRAW_VALIDATED_VERSION}")
        endif()
        target_include_directories(iprEngine PUBLIC ${LIBRAW_INCLUDE_DIR})
        target_link_libraries(iprEngine PUBLIC ${LIBRAW_LIBRARY})
        target_compile_definitions(iprEngine PUBLIC IPR_WITH_LIBRAW=1)
        message(STATUS "LibRaw enabled: CR2/CR3/DNG import is available")
    else()
        message(FATAL_ERROR "IPR_ENABLE_LIBRAW=ON requires LibRaw. Install it or explicitly disable RAW support.")
    endif()
endif()

qt_add_executable(appIPR
    MANUAL_FINALIZATION
    src/app/main.cpp
)

qt_add_qml_module(appIPR
    URI IPR
    VERSION 1.0
    QML_FILES ${IPR_QML_FILES}
)

target_link_libraries(appIPR PRIVATE iprEngine)
# i18n/ipr_en.ts holds the English texts and i18n/ipr_fr.ts the French plural forms; their .qm
# files are built into the application under :/i18n. Update them with the update_translations
# target after a text changes.
qt_add_translations(appIPR
    SOURCE_TARGETS appIPR iprEngine
    TS_FILE_BASE ipr
    TS_FILE_DIR i18n
    RESOURCE_PREFIX /i18n
    LUPDATE_OPTIONS -locations none -no-obsolete)
if(WIN32 AND IPR_ENABLE_ONNX_RUNTIME)
    # The runtime DLLs beside the executable for development runs; install() deploys them in packages.
    foreach(runtime IN LISTS IPR_NEURAL_RUNTIME_FILES)
        add_custom_command(TARGET appIPR POST_BUILD COMMAND ${CMAKE_COMMAND}
            -E copy_if_different "${runtime}" "$<TARGET_FILE_DIR:appIPR>")
    endforeach()
endif()
# The version shown by the application, written at each build (cmake/IprVersion.cmake).
find_package(Git QUIET)
set(IPR_VERSION_HEADER "${CMAKE_CURRENT_BINARY_DIR}/generated/IprVersion.h")
add_custom_target(iprVersion
    COMMAND ${CMAKE_COMMAND} "-DLABEL=${IPR_RELEASE_LABEL}" "-DGIT=${GIT_EXECUTABLE}"
            "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}" "-DOUTPUT=${IPR_VERSION_HEADER}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IprVersion.cmake"
    BYPRODUCTS "${IPR_VERSION_HEADER}"
    COMMENT "IPR version: the release label or the Git description"
    VERBATIM)
add_dependencies(appIPR iprVersion)
target_include_directories(appIPR PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")

# Console tools, intentionally independent of the QML application/sidecar
# lifecycle: TIFF exports for visual review and in-memory renders for analysis,
# from the same test recipes.
if(IPR_BUILD_TOOLS)
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/tools/TestRecipes.cpp")
        message(FATAL_ERROR "IPR_BUILD_TOOLS=ON needs src/tools, absent from this tree (main carries production code only): configure with -DIPR_BUILD_TOOLS=OFF")
    endif()
    add_library(iprTestRecipes STATIC src/tools/TestRecipes.cpp)
    target_include_directories(iprTestRecipes PUBLIC src/tools)
    target_link_libraries(iprTestRecipes PUBLIC iprEngine)
    add_executable(iprGenerateTests src/tools/generate_test_images.cpp src/tools/ParallelJobs.cpp)
    target_link_libraries(iprGenerateTests PRIVATE iprTestRecipes)
    add_executable(iprRenderServer src/tools/render_server.cpp)
    target_link_libraries(iprRenderServer PRIVATE iprTestRecipes)
    add_executable(iprSidecarDump src/tools/sidecar_dump.cpp src/tools/SidecarJson.cpp)
    target_link_libraries(iprSidecarDump PRIVATE iprEngine)
    add_executable(iprSidecarAudit src/tools/sidecar_audit.cpp)
    target_link_libraries(iprSidecarAudit PRIVATE iprEngine)
    # Screenshots of the interface for the website; it reads the QML module of appIPR.
    qt_add_executable(iprUiCaptures src/tools/ui_captures.cpp)
    target_link_libraries(iprUiCaptures PRIVATE iprEngine)
    add_dependencies(iprUiCaptures appIPR)
endif()

set_target_properties(appIPR PROPERTIES
    MACOSX_BUNDLE_GUI_IDENTIFIER org.ipr.ImageProcessingRoom
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
)

include(GNUInstallDirs)
install(TARGETS appIPR
    BUNDLE DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
if(IPR_ENABLE_ONNX_RUNTIME AND IPR_NEURAL_MODEL)
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/packaging/neural-model.json" ipr_model_manifest)
    string(JSON ipr_model_id GET "${ipr_model_manifest}" model_id)
    string(JSON ipr_model_sha GET "${ipr_model_manifest}" sha256)
    if(NOT ipr_model_id MATCHES "^[A-Za-z0-9][A-Za-z0-9._-]*$")
        message(FATAL_ERROR "Invalid neural model identifier")
    endif()
    file(SHA256 "${IPR_NEURAL_MODEL}" ipr_actual_model_sha)
    if(NOT ipr_actual_model_sha STREQUAL ipr_model_sha)
        message(FATAL_ERROR "Neural model SHA-256 does not match packaging/neural-model.json")
    endif()
    if(APPLE)
        set(ipr_model_destination "appIPR.app/Contents/MacOS/models")
    else()
        set(ipr_model_destination "${CMAKE_INSTALL_BINDIR}/models")
    endif()
    install(FILES "${IPR_NEURAL_MODEL}" DESTINATION "${ipr_model_destination}"
        RENAME "${ipr_model_id}.onnx" COMPONENT NeuralModel)
    add_custom_command(TARGET appIPR POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:appIPR>/models"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${IPR_NEURAL_MODEL}"
            "$<TARGET_FILE_DIR:appIPR>/models/${ipr_model_id}.onnx")
endif()
# Object detection model (B5): a folder holding encoder.onnx and decoder.onnx, checked against
# packaging/segmentation-model.json and installed under its identifier (SegmentationService).
set(IPR_SEGMENTATION_MODEL_DIR "" CACHE PATH "Folder of the shipped segmentation model (encoder.onnx, decoder.onnx)")
if(IPR_ENABLE_ONNX_RUNTIME AND IPR_SEGMENTATION_MODEL_DIR)
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/packaging/segmentation-model.json" ipr_segmentation_manifest)
    string(JSON ipr_segmentation_id GET "${ipr_segmentation_manifest}" model_id)
    if(NOT ipr_segmentation_id MATCHES "^[A-Za-z0-9][A-Za-z0-9._-]*$")
        message(FATAL_ERROR "packaging/segmentation-model.json names no valid model")
    endif()
    foreach(part IN ITEMS encoder decoder)
        string(JSON ipr_segmentation_sha GET "${ipr_segmentation_manifest}" "${part}_sha256")
        file(SHA256 "${IPR_SEGMENTATION_MODEL_DIR}/${part}.onnx" ipr_actual_segmentation_sha)
        if(NOT ipr_actual_segmentation_sha STREQUAL ipr_segmentation_sha)
            message(FATAL_ERROR "Segmentation ${part} SHA-256 does not match packaging/segmentation-model.json")
        endif()
        if(APPLE)
            set(ipr_segmentation_destination "appIPR.app/Contents/MacOS/models")
        else()
            set(ipr_segmentation_destination "${CMAKE_INSTALL_BINDIR}/models")
        endif()
        install(FILES "${IPR_SEGMENTATION_MODEL_DIR}/${part}.onnx" DESTINATION "${ipr_segmentation_destination}"
            RENAME "${ipr_segmentation_id}-${part}.onnx" COMPONENT SegmentationModel)
        add_custom_command(TARGET appIPR POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:appIPR>/models"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${IPR_SEGMENTATION_MODEL_DIR}/${part}.onnx"
                "$<TARGET_FILE_DIR:appIPR>/models/${ipr_segmentation_id}-${part}.onnx")
    endforeach()
endif()
# IPR's base styles: what a camera develops with where no other profile is installed.
file(GLOB IPR_OWN_PROFILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/profiles/dcp/* IPR *.dcp")
if(NOT IPR_OWN_PROFILES)
    message(FATAL_ERROR "IPR's profiles are missing: run scripts/build_ipr_profiles.py")
endif()
add_custom_command(TARGET appIPR POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:appIPR>/profiles/dcp"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${IPR_OWN_PROFILES} "$<TARGET_FILE_DIR:appIPR>/profiles/dcp"
    VERBATIM)
if(APPLE)
    set(IPR_TOOL_DESTINATION "appIPR.app/Contents/MacOS")
    set(IPR_DATA_DESTINATION "appIPR.app/Contents/Resources")
else()
    set(IPR_TOOL_DESTINATION "${CMAKE_INSTALL_BINDIR}")
    set(IPR_DATA_DESTINATION "${CMAKE_INSTALL_DATADIR}/IPR")
endif()
if(IPR_BUILD_TOOLS)
    install(TARGETS iprGenerateTests RUNTIME DESTINATION "${IPR_TOOL_DESTINATION}")
endif()
install(FILES config/ipr-ui.ini config/raw-normalization.json config/noise-laws.json DESTINATION "${IPR_DATA_DESTINATION}/config")
install(FILES packaging/profiles-index.json DESTINATION "${IPR_DATA_DESTINATION}/profiles" RENAME index.json)
install(FILES ${IPR_OWN_PROFILES} DESTINATION "${IPR_DATA_DESTINATION}/profiles/dcp")
install(DIRECTORY DESTINATION "${IPR_DATA_DESTINATION}/profiles/lcp")
# The notices of what the package ships: not the Adobe DNG SDK (not integrated) nor the CDDL
# option of LibRaw (IPR uses its LGPL option).
install(DIRECTORY licenses/ DESTINATION "${IPR_DATA_DESTINATION}/licenses"
        PATTERN "ADOBE-DNG-SDK.txt" EXCLUDE PATTERN "CDDL-1.0.txt" EXCLUDE)
install(FILES LICENSE DESTINATION "${IPR_DATA_DESTINATION}/licenses" RENAME IPR-AGPL-3.0.txt)
install(FILES packaging/README.md DESTINATION "${IPR_DATA_DESTINATION}")
qt_finalize_executable(appIPR)
include(cmake/Deployment.cmake)

if(IPR_BUILD_RAW_BENCHMARK AND IPR_ENABLE_LIBRAW AND
   LIBRAW_INCLUDE_DIR AND LIBRAW_LIBRARY)
    add_executable(rawLoadBenchmark tests/raw_load_benchmark.cpp)
    target_link_libraries(rawLoadBenchmark PRIVATE iprEngine)
endif()

# The tests exercise the tools and live under tests/: both must be present.
if(BUILD_TESTING AND NOT IPR_BUILD_TOOLS)
    message(FATAL_ERROR "BUILD_TESTING=ON needs IPR_BUILD_TOOLS=ON (the tests use the analysis tools)")
endif()
if(BUILD_TESTING AND NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    message(FATAL_ERROR "BUILD_TESTING=ON needs tests/, absent from this tree (main carries production code only): configure with -DBUILD_TESTING=OFF")
endif()
if(BUILD_TESTING)
    add_executable(guideRefinementProbe tests/guide_refinement_probe.cpp)
    target_link_libraries(guideRefinementProbe PRIVATE iprEngine)
    add_test(NAME guideRefinementTests COMMAND guideRefinementProbe --self-test)
    set_tests_properties(guideRefinementTests PROPERTIES TIMEOUT 10 LABELS "unit;detection")
endif()
if(BUILD_TESTING AND IPR_ENABLE_LIBRAW AND LIBRAW_INCLUDE_DIR AND LIBRAW_LIBRARY)
    add_executable(editorLifecycleTests tests/editor_lifecycle_test.cpp)
    target_link_libraries(editorLifecycleTests PRIVATE iprEngine)
    add_test(NAME editorLifecycleTests COMMAND editorLifecycleTests)
    set_tests_properties(editorLifecycleTests PROPERTIES TIMEOUT 10 LABELS "unit;pipeline;lifecycle")
    # Manual corpus diagnostic, never part of the default build or CTest.
    add_executable(tonalBaseProbe EXCLUDE_FROM_ALL tests/tonal_base_probe.cpp)
    target_link_libraries(tonalBaseProbe PRIVATE iprEngine)
    add_executable(rawNormalizationCorpusProbe EXCLUDE_FROM_ALL tests/raw_normalization_corpus_probe.cpp)
    target_link_libraries(rawNormalizationCorpusProbe PRIVATE iprEngine)
    # Demosaicing study: LibRaw algorithms and IPR's RCD on the same RAW (manual, not in CTest).
    add_executable(demosaicProbe EXCLUDE_FROM_ALL tests/demosaic_probe.cpp)
    target_link_libraries(demosaicProbe PRIVATE iprEngine)
    add_executable(openingLatencyProbe EXCLUDE_FROM_ALL tests/opening_latency_probe.cpp)
    target_link_libraries(openingLatencyProbe PRIVATE iprEngine)
    # A slider step to its preview, in the real editor (manual, not in CTest).
    add_executable(editLatencyProbe EXCLUDE_FROM_ALL tests/edit_latency_probe.cpp)
    target_link_libraries(editLatencyProbe PRIVATE iprEngine)
    qt_add_resources(editLatencyProbe ipr_latency_probe_qml PREFIX "/IPR" FILES ${IPR_QML_FILES})
    # Culling (#91): previews, fast navigation and peak memory (manual, not in CTest).
    add_executable(cullingLatencyProbe EXCLUDE_FROM_ALL tests/culling_latency_probe.cpp)
    target_link_libraries(cullingLatencyProbe PRIVATE iprEngine $<$<PLATFORM_ID:Windows>:psapi>)
    # Adaptive preview, step 1: cost of the zoom's full-resolution render (manual, not in CTest).
    add_executable(detailRenderProbe EXCLUDE_FROM_ALL tests/detail_render_probe.cpp)
    target_link_libraries(detailRenderProbe PRIVATE iprEngine)
    add_executable(wbCameraProbe EXCLUDE_FROM_ALL tests/wb_camera_probe.cpp)
    target_link_libraries(wbCameraProbe PRIVATE iprEngine)
    add_executable(rawOpeningProbe EXCLUDE_FROM_ALL tests/raw_opening_probe.cpp)
    target_link_libraries(rawOpeningProbe PRIVATE iprEngine)
    add_executable(rawOpeningTrials EXCLUDE_FROM_ALL tests/raw_opening_trials.cpp)
    target_link_libraries(rawOpeningTrials PRIVATE iprEngine)
    add_executable(rawOpeningSplineTests tests/raw_opening_trials.cpp)
    target_link_libraries(rawOpeningSplineTests PRIVATE iprEngine)
    add_test(NAME rawOpeningSplineTests COMMAND rawOpeningSplineTests --self-test)
    set_tests_properties(rawOpeningSplineTests PROPERTIES LABELS "unit;raw;diagnostic")
    add_executable(rawOpeningProbeTests tests/raw_opening_probe_test.cpp)
    target_link_libraries(rawOpeningProbeTests PRIVATE iprEngine)
    add_test(NAME rawOpeningProbeTests COMMAND rawOpeningProbeTests)
    set_tests_properties(rawOpeningProbeTests PROPERTIES LABELS "unit;raw;diagnostic")
endif()
if(BUILD_TESTING)
    # Pure numerical experiment: no image corpus, Qt plugin or production renderer.
    add_executable(rawHighlightHeadroomTests tests/raw_highlight_headroom_test.cpp)
    target_compile_features(rawHighlightHeadroomTests PRIVATE cxx_std_17)
    add_test(NAME rawHighlightHeadroomTests COMMAND rawHighlightHeadroomTests)
    set_tests_properties(rawHighlightHeadroomTests PROPERTIES LABELS "unit;raw;diagnostic" TIMEOUT 10)
    function(ipr_add_test target source)
        add_executable(${target} ${source})
        target_link_libraries(${target} PRIVATE iprEngine)
        add_test(NAME ${target} COMMAND ${target})
    endfunction()

    ipr_add_test(colorPipelineTests tests/color_pipeline_test.cpp)
    ipr_add_test(exportDestinationsTests tests/export_destinations_test.cpp)
    set_tests_properties(exportDestinationsTests PROPERTIES LABELS "unit;remote;export" TIMEOUT 55
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
    add_executable(noiseQualificationTests tests/noise_qualification_test.cpp)
    target_link_libraries(noiseQualificationTests PRIVATE iprEngine)
    add_test(NAME noiseQualificationTests COMMAND noiseQualificationTests
             ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/noise-qualification-parity-v1.json)
    set_tests_properties(noiseQualificationTests PROPERTIES LABELS "unit;noise" TIMEOUT 60)
    ipr_add_test(noiseReportTests tests/noise_report_test.cpp)
    add_executable(noiseSessionTests tests/noise_session_test.cpp)
    target_link_libraries(noiseSessionTests PRIVATE iprEngine)
    add_test(NAME noiseSessionTests COMMAND noiseSessionTests
             ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/noise-session-parity-v1.json)
    set_tests_properties(noiseSessionTests PROPERTIES LABELS "unit;noise" TIMEOUT 60)
    ipr_add_test(languageTests tests/language_test.cpp)
    set_tests_properties(languageTests PROPERTIES LABELS "unit;i18n" TIMEOUT 60)
    add_executable(lensfunCalibrationTests tests/lensfun_calibration_test.cpp)
    target_link_libraries(lensfunCalibrationTests PRIVATE iprEngine)
    add_test(NAME lensfunCalibrationTests COMMAND lensfunCalibrationTests
             ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/lensfun-parity-v1.json)
    set_tests_properties(lensfunCalibrationTests PROPERTIES LABELS "unit;profiles" TIMEOUT 60)
    add_executable(cameraProfileLibraryTests tests/camera_profile_library_test.cpp)
    target_link_libraries(cameraProfileLibraryTests PRIVATE iprEngine)
    add_test(NAME cameraProfileLibraryTests COMMAND cameraProfileLibraryTests ${CMAKE_CURRENT_SOURCE_DIR}/profiles/dcp)
    set_tests_properties(cameraProfileLibraryTests PROPERTIES LABELS "unit;profiles" TIMEOUT 60)
    ipr_add_test(cameraProfilesQmlTests tests/camera_profiles_qml_test.cpp)
    target_compile_definitions(cameraProfilesQmlTests PRIVATE IPR_QML_DIRECTORY="${IPR_SOURCE_ROOT}/qml")
    set_tests_properties(cameraProfilesQmlTests PROPERTIES LABELS "unit;profiles;qml" TIMEOUT 60
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic")
    add_executable(lensSourceTests tests/lens_source_test.cpp)
    target_link_libraries(lensSourceTests PRIVATE iprEngine)
    add_test(NAME lensSourceTests COMMAND lensSourceTests
             ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/lensfun-parity-v1.json)
    set_tests_properties(lensSourceTests PROPERTIES LABELS "unit;profiles" TIMEOUT 120)
    ipr_add_test(noiseAssistantTests tests/noise_assistant_test.cpp)
    set_tests_properties(noiseAssistantTests PROPERTIES LABELS "unit;noise" TIMEOUT 120)
    add_executable(iprNoiseThresholdProbe EXCLUDE_FROM_ALL tests/noise_threshold_probe.cpp)
    target_link_libraries(iprNoiseThresholdProbe PRIVATE iprEngine)
    add_executable(noiseQualificationServiceTests tests/noise_qualification_service_test.cpp)
    target_link_libraries(noiseQualificationServiceTests PRIVATE iprEngine)
    add_test(NAME noiseQualificationServiceTests COMMAND noiseQualificationServiceTests
             ${CMAKE_CURRENT_SOURCE_DIR}/config/noise-laws.json)
    set_tests_properties(noiseQualificationServiceTests PROPERTIES LABELS "unit;noise" TIMEOUT 180)
    ipr_add_test(noiseProfilesTests tests/noise_profiles_test.cpp)
    set_tests_properties(noiseProfilesTests PROPERTIES LABELS "unit;noise" TIMEOUT 60)
    add_executable(noisePairMeasureTests tests/noise_pair_measure_test.cpp)
    target_link_libraries(noisePairMeasureTests PRIVATE iprEngine)
    add_test(NAME noisePairMeasureTests COMMAND noisePairMeasureTests
             ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/noise-paired-cfa-parity-v1.json)
    set_tests_properties(noisePairMeasureTests PROPERTIES LABELS "unit;noise" TIMEOUT 120)
    set_tests_properties(noiseReportTests PROPERTIES LABELS "unit;noise" TIMEOUT 60)
    ipr_add_test(rec2020PipelineTests tests/rec2020_pipeline_test.cpp)
    set_tests_properties(rec2020PipelineTests PROPERTIES LABELS "unit;pipeline;colour" TIMEOUT 60)
    ipr_add_test(renderStageCacheTests tests/render_stage_cache_test.cpp)
    set_tests_properties(renderStageCacheTests PROPERTIES LABELS "unit;pipeline;cache" TIMEOUT 120)
    ipr_add_test(vibranceMathTests tests/vibrance_math_test.cpp)
    set_tests_properties(vibranceMathTests PROPERTIES LABELS "unit;pipeline;colour")
    # The image layer without Qt: only the standard library.
    add_executable(imageCoreTests tests/image_core_test.cpp)
    target_link_libraries(imageCoreTests PRIVATE iprImage)
    add_test(NAME imageCoreTests COMMAND imageCoreTests)
    set_tests_properties(imageCoreTests PROPERTIES LABELS "unit;image")
    add_executable(imageFiltersTests tests/image_filters_test.cpp)
    target_link_libraries(imageFiltersTests PRIVATE iprImage)
    add_test(NAME imageFiltersTests COMMAND imageFiltersTests)
    set_tests_properties(imageFiltersTests PROPERTIES LABELS "unit;image")
    add_executable(iprExportModuleProbe EXCLUDE_FROM_ALL tests/export_module_probe.cpp)
    target_link_libraries(iprExportModuleProbe PRIVATE iprEngine)
    add_executable(imageResizeTests tests/image_resize_test.cpp)
    target_link_libraries(imageResizeTests PRIVATE iprImage)
    add_test(NAME imageResizeTests COMMAND imageResizeTests)
    set_tests_properties(imageResizeTests PROPERTIES LABELS "unit;image")
    add_executable(imageArrangeTests tests/image_arrange_test.cpp)
    target_link_libraries(imageArrangeTests PRIVATE iprImage)
    add_test(NAME imageArrangeTests COMMAND imageArrangeTests)
    set_tests_properties(imageArrangeTests PROPERTIES LABELS "unit;image")
    add_executable(imageWarpTests tests/image_warp_test.cpp)
    target_link_libraries(imageWarpTests PRIVATE iprImage)
    add_test(NAME imageWarpTests COMMAND imageWarpTests)
    set_tests_properties(imageWarpTests PROPERTIES LABELS "unit;image")
    add_executable(imageNeighbourhoodTests tests/image_neighbourhood_test.cpp)
    target_link_libraries(imageNeighbourhoodTests PRIVATE iprImage)
    add_test(NAME imageNeighbourhoodTests COMMAND imageNeighbourhoodTests)
    set_tests_properties(imageNeighbourhoodTests PROPERTIES LABELS "unit;image")
    add_executable(imagePixelsTests tests/image_pixels_test.cpp)
    target_link_libraries(imagePixelsTests PRIVATE iprImage)
    add_test(NAME imagePixelsTests COMMAND imagePixelsTests)
    set_tests_properties(imagePixelsTests PROPERTIES LABELS "unit;image")
    add_executable(imageAnalysisTests tests/image_analysis_test.cpp)
    target_link_libraries(imageAnalysisTests PRIVATE iprImage)
    add_test(NAME imageAnalysisTests COMMAND imageAnalysisTests)
    set_tests_properties(imageAnalysisTests PROPERTIES LABELS "unit;image")
    ipr_add_test(adjustmentTableTests tests/adjustment_table_test.cpp)
    set_tests_properties(adjustmentTableTests PROPERTIES LABELS "unit")
    ipr_add_test(renderChainTests tests/render_chain_test.cpp)
    set_tests_properties(renderChainTests PROPERTIES LABELS "unit;pipeline")
    ipr_add_test(lineDetectionTests tests/line_detection_test.cpp)
    set_tests_properties(lineDetectionTests PROPERTIES LABELS "unit;detection")
    ipr_add_test(detailProcessingTests tests/detail_processing_test.cpp)
    add_executable(iprGeometryAudit tests/geometry_audit.cpp)
    target_link_libraries(iprGeometryAudit PRIVATE iprEngine)
    add_executable(iprLineAudit tests/line_audit.cpp)
    target_link_libraries(iprLineAudit PRIVATE iprEngine)
    add_executable(iprStackAudit tests/stack_audit.cpp)
    target_link_libraries(iprStackAudit PRIVATE iprEngine)
    if(WIN32)
        target_link_libraries(iprStackAudit PRIVATE psapi)
    endif()
    # Manual measurement of the HDR merge on a real bracketed series (plan B9, H2).
    add_executable(iprHdrAudit tests/hdr_audit.cpp)
    target_link_libraries(iprHdrAudit PRIVATE iprEngine)
    if(WIN32)
        target_link_libraries(iprHdrAudit PRIVATE psapi)
    endif()
    ipr_add_test(cameraDngTests tests/camera_dng_test.cpp)
    target_compile_definitions(cameraDngTests PRIVATE IPR_OWN_PROFILE_DIRECTORY="${CMAKE_CURRENT_SOURCE_DIR}/profiles/dcp")
    ipr_add_test(halfFloatTests tests/half_float_test.cpp)
    set_tests_properties(halfFloatTests PROPERTIES LABELS "unit;export" TIMEOUT 30)
    ipr_add_test(noiseLawTests tests/noise_law_test.cpp)
    ipr_add_test(cfaNoiseStageTests tests/cfa_noise_stage_test.cpp)
    ipr_add_test(neuralCfaTests tests/neural_cfa_test.cpp)
    set_tests_properties(neuralCfaTests PROPERTIES LABELS "unit;raw;noise" TIMEOUT 60)
    ipr_add_test(segmentationModelTests tests/segmentation_model_test.cpp)
    target_compile_definitions(segmentationModelTests PRIVATE
        SEGMENTATION_MANIFEST="${CMAKE_SOURCE_DIR}/packaging/segmentation-model.json")
    set_tests_properties(segmentationModelTests PROPERTIES LABELS "unit;detection" TIMEOUT 60)
    if(IPR_ENABLE_ONNX_RUNTIME AND IPR_SEGMENTATION_MODEL_DIR)
        # The shipped model refines a gesture through the editor's refinement (B5).
        add_test(NAME segmentationModelRefinement COMMAND segmentationModelTests "${IPR_SEGMENTATION_MODEL_DIR}")
        set_tests_properties(segmentationModelRefinement PROPERTIES LABELS "integration;detection" TIMEOUT 300)
    endif()
    # Choosing an object by clicks in the editor (B6): the refusal without the model, and with
    # the shipped model a retouch and a mask from a click.
    ipr_add_test(editorObjectSelectionTests tests/editor_object_selection_test.cpp)
    target_compile_definitions(editorObjectSelectionTests PRIVATE
        SEGMENTATION_MANIFEST="${CMAKE_SOURCE_DIR}/packaging/segmentation-model.json")
    set_tests_properties(editorObjectSelectionTests PROPERTIES LABELS "unit;detection;retouch" TIMEOUT 120)
    if(IPR_ENABLE_ONNX_RUNTIME AND IPR_SEGMENTATION_MODEL_DIR)
        add_test(NAME editorObjectSelection COMMAND editorObjectSelectionTests "${IPR_SEGMENTATION_MODEL_DIR}")
        set_tests_properties(editorObjectSelection PROPERTIES LABELS "integration;detection;retouch" TIMEOUT 600)
    endif()
    # Manual check: RAW files decoded with the network, their noise law qualified or estimated.
    add_executable(neuralEstimatedDecodeProbe EXCLUDE_FROM_ALL tests/neural_estimated_decode_probe.cpp)
    target_link_libraries(neuralEstimatedDecodeProbe PRIVATE iprEngine)
    if(IPR_ENABLE_ONNX_RUNTIME AND IPR_NEURAL_MODEL)
        add_test(NAME neuralCfaModelTests COMMAND neuralCfaTests "${IPR_NEURAL_MODEL}" "${CMAKE_SOURCE_DIR}/packaging/neural-model.json")
        set_tests_properties(neuralCfaModelTests PROPERTIES LABELS "integration;raw;noise" TIMEOUT 300)
    endif()
    set_tests_properties(cfaNoiseStageTests PROPERTIES LABELS "unit;raw;noise" TIMEOUT 30)
    set_tests_properties(noiseLawTests PROPERTIES LABELS "unit;raw;noise" TIMEOUT 30)
    set_tests_properties(cameraDngTests PROPERTIES LABELS "unit;stack;export" TIMEOUT 60)
    add_executable(profilesProbe EXCLUDE_FROM_ALL tests/profiles_probe.cpp)
    target_link_libraries(profilesProbe PRIVATE iprEngine)
    add_executable(decoderParityProbe EXCLUDE_FROM_ALL tests/decoder_parity_probe.cpp)
    target_link_libraries(decoderParityProbe PRIVATE iprEngine)
    add_executable(iprPanoramaAudit tests/panorama_audit.cpp)
    target_link_libraries(iprPanoramaAudit PRIVATE iprEngine)
    if(WIN32)
        target_link_libraries(iprPanoramaAudit PRIVATE psapi)
    endif()
    ipr_add_test(retouchTests tests/retouch_test.cpp)
    add_executable(iprRetouchGeometryAudit tests/retouch_geometry_audit.cpp)
    target_link_libraries(iprRetouchGeometryAudit PRIVATE iprEngine)
    if(WIN32)
        target_link_libraries(iprRetouchGeometryAudit PRIVATE psapi)
    endif()
    set_tests_properties(retouchTests PROPERTIES LABELS "unit;retouch" TIMEOUT 120)
    ipr_add_test(editorPreviewParityTests tests/editor_preview_parity_test.cpp)
    set_tests_properties(editorPreviewParityTests PROPERTIES LABELS "unit;pipeline;editor" TIMEOUT 300)
    ipr_add_test(editorRetouchTests tests/editor_retouch_test.cpp)
    set_tests_properties(editorRetouchTests PROPERTIES LABELS "unit;retouch" TIMEOUT 180)
    ipr_add_test(carouselTests tests/carousel_test.cpp)
    set_tests_properties(carouselTests PROPERTIES LABELS "unit;carousel" TIMEOUT 30)
    ipr_add_test(carouselSessionTests tests/carousel_session_test.cpp)
    set_tests_properties(carouselSessionTests PROPERTIES LABELS "unit;carousel" TIMEOUT 120)
    ipr_add_test(panoramaTests tests/panorama_test.cpp)
    set_tests_properties(panoramaTests PROPERTIES LABELS "unit;panorama" TIMEOUT 180)
    ipr_add_test(stackSessionTests tests/stack_session_test.cpp)
    set_tests_properties(stackSessionTests PROPERTIES LABELS "unit;stack" TIMEOUT 180)
    ipr_add_test(stackTests tests/stack_test.cpp)
    # Stacking is a long, known action: about 140 s alone, more when the suite runs in parallel.
    set_tests_properties(stackTests PROPERTIES LABELS "unit;stack" TIMEOUT 600)
    ipr_add_test(hdrMergeTests tests/hdr_merge_test.cpp)
    set_tests_properties(hdrMergeTests PROPERTIES LABELS "unit;hdr" TIMEOUT 60)
    ipr_add_test(hdrJobTests tests/hdr_job_test.cpp)
    set_tests_properties(hdrJobTests PROPERTIES LABELS "unit;hdr" TIMEOUT 180)
    ipr_add_test(geometryTests tests/geometry_test.cpp)
    set_tests_properties(geometryTests PROPERTIES LABELS "unit;geometry" TIMEOUT 60)
    ipr_add_test(localContrastTests tests/local_contrast_test.cpp)
    ipr_add_test(dehazeTests tests/dehaze_test.cpp)
    ipr_add_test(grainTests tests/grain_test.cpp)
    ipr_add_test(colorGradingTests tests/color_grading_test.cpp)
    ipr_add_test(imageExportTests tests/image_export_test.cpp)
    ipr_add_test(editorBatchTests tests/batch_test.cpp)
    ipr_add_test(editSessionTests tests/edit_session_test.cpp)
    set_tests_properties(editSessionTests PROPERTIES LABELS "unit;history" TIMEOUT 60)
    ipr_add_test(exportServiceTests tests/export_service_test.cpp)
    ipr_add_test(photoSignatureTests tests/photo_signature_test.cpp)
    set_tests_properties(photoSignatureTests PROPERTIES LABELS "unit;export;signature" TIMEOUT 60
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    ipr_add_test(signatureEditorTests tests/signature_editor_test.cpp)
    set_tests_properties(signatureEditorTests PROPERTIES LABELS "unit;export;signature;editor" TIMEOUT 120
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    ipr_add_test(signatureQmlTests tests/signature_qml_test.cpp)
    target_compile_definitions(signatureQmlTests PRIVATE IPR_QML_DIRECTORY="${IPR_SOURCE_ROOT}/qml")
    set_tests_properties(signatureQmlTests PROPERTIES LABELS "unit;signature;qml" TIMEOUT 60
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic")
    ipr_add_test(imageLoadingTests tests/image_loading_test.cpp)
    ipr_add_test(prefetcherTests tests/prefetcher_test.cpp)
    ipr_add_test(renderJobsTests tests/render_jobs_test.cpp)
    set_tests_properties(renderJobsTests PROPERTIES LABELS "unit;render" TIMEOUT 120)
    set_tests_properties(prefetcherTests PROPERTIES LABELS "unit;cache" TIMEOUT 60)
    set_tests_properties(imageLoadingTests PROPERTIES LABELS "unit;cache" TIMEOUT 120)
    ipr_add_test(rawSelectionTests tests/raw_selection_test.cpp)
    ipr_add_test(photoInfoTests tests/photo_info_test.cpp)
    ipr_add_test(beforeDevelopmentTests tests/before_development_test.cpp)
    set_tests_properties(beforeDevelopmentTests PROPERTIES LABELS "unit;editor" TIMEOUT 60)
    set_tests_properties(photoInfoTests PROPERTIES LABELS "unit;editor" TIMEOUT 30)
    set_tests_properties(rawSelectionTests PROPERTIES LABELS "unit;raw" TIMEOUT 60)
    set_tests_properties(exportServiceTests PROPERTIES LABELS "unit;export" TIMEOUT 60)
    set_tests_properties(editorBatchTests PROPERTIES LABELS "unit;export;batch" TIMEOUT 180)
    ipr_add_test(sidecarTests tests/sidecar_test.cpp)
    target_compile_definitions(sidecarTests PRIVATE IPR_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
    ipr_add_test(sidecarJsonTests tests/sidecar_json_test.cpp)
    target_sources(sidecarJsonTests PRIVATE src/tools/SidecarJson.cpp)
    target_include_directories(sidecarJsonTests PRIVATE src/tools)
    ipr_add_test(editHistoryTests tests/edit_history_test.cpp)
    ipr_add_test(localAdjustmentsTests tests/local_adjustments_test.cpp)
    ipr_add_test(maskAssetsTests tests/mask_assets_test.cpp)
    add_executable(iprMasksAudit tests/masks_audit.cpp)
    target_link_libraries(iprMasksAudit PRIVATE iprEngine)
    ipr_add_test(localValuesTests tests/local_values_test.cpp)
    ipr_add_test(editorGeometryTests tests/editor_geometry_test.cpp)
    set_tests_properties(editorGeometryTests PROPERTIES LABELS "unit;geometry" TIMEOUT 120)
    ipr_add_test(editorMasksTests tests/editor_masks_test.cpp)
    set_tests_properties(editorMasksTests PROPERTIES LABELS "unit;masks" TIMEOUT 180)
    ipr_add_test(editorHistoryTests tests/editor_history_test.cpp)
    set_tests_properties(editorHistoryTests PROPERTIES LABELS "unit;history" TIMEOUT 120)
    ipr_add_test(editorDetailTests tests/editor_detail_test.cpp)
    set_tests_properties(editorDetailTests PROPERTIES LABELS "unit;zoom" TIMEOUT 180)
    ipr_add_test(detailTilesTests tests/detail_tiles_test.cpp)
    set_tests_properties(detailTilesTests PROPERTIES LABELS "unit;zoom" TIMEOUT 30)
    ipr_add_test(folderRefreshTests tests/folder_refresh_test.cpp)
    set_tests_properties(folderRefreshTests PROPERTIES LABELS "unit;batch" TIMEOUT 120)
    ipr_add_test(fileDuplicationTests tests/file_duplication_test.cpp)
    set_tests_properties(fileDuplicationTests PROPERTIES LABELS "unit;editor" TIMEOUT 120
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    ipr_add_test(presetTests tests/preset_test.cpp)
    set_tests_properties(presetTests PROPERTIES LABELS "unit;editor;batch" TIMEOUT 120
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    ipr_add_test(presetsQmlTests tests/presets_qml_test.cpp)
    target_compile_definitions(presetsQmlTests PRIVATE IPR_QML_DIRECTORY="${IPR_SOURCE_ROOT}/qml")
    set_tests_properties(presetsQmlTests PROPERTIES LABELS "unit;editor;qml" TIMEOUT 120
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic")
    ipr_add_test(imageFilterTests tests/image_filter_test.cpp)
    set_tests_properties(imageFilterTests PROPERTIES LABELS "unit;ui" TIMEOUT 60)
    ipr_add_test(toneRecoveryTests tests/tone_recovery_test.cpp)
    set_tests_properties(toneRecoveryTests PROPERTIES LABELS "unit;pipeline;lighting")
    add_executable(testImageGeneratorTests tests/test_image_generator_test.cpp)
    target_link_libraries(testImageGeneratorTests PRIVATE iprTestRecipes)
    add_dependencies(testImageGeneratorTests iprGenerateTests)
    add_test(NAME testImageGeneratorTests
        COMMAND testImageGeneratorTests $<TARGET_FILE:iprGenerateTests>)
    set_tests_properties(testImageGeneratorTests PROPERTIES
        LABELS "unit;export;generator" TIMEOUT 120)
    ipr_add_test(colorMixerMathTests tests/color_mixer_math_test.cpp)
    ipr_add_test(pointColorTests tests/point_color_test.cpp)
    ipr_add_test(toneCurveTests tests/tone_curve_test.cpp)
    ipr_add_test(rawInputTests tests/raw_input_test.cpp)
    ipr_add_test(rawDevelopmentTests tests/raw_development_test.cpp)
    ipr_add_test(parallelJobsTests tests/parallel_jobs_test.cpp)
    target_sources(parallelJobsTests PRIVATE src/tools/ParallelJobs.cpp)
    target_include_directories(parallelJobsTests PRIVATE src/tools)
    set_tests_properties(parallelJobsTests PROPERTIES LABELS "unit;generator;thread" TIMEOUT 20)
    ipr_add_test(taskRunnerTests tests/task_runner_test.cpp)
    set_tests_properties(taskRunnerTests PROPERTIES LABELS "unit;thread" TIMEOUT 30)
    set_tests_properties(rawInputTests rawDevelopmentTests PROPERTIES LABELS "unit;raw")
    set_tests_properties(toneCurveTests PROPERTIES LABELS "unit;pipeline;curves")
    set_tests_properties(pointColorTests PROPERTIES LABELS "unit;pipeline;colour")
    add_executable(colorMixerNeutralProbe tests/color_mixer_neutral_probe.cpp)
    target_link_libraries(colorMixerNeutralProbe PRIVATE iprEngine)
    add_test(NAME colorMixerNeutralTests COMMAND colorMixerNeutralProbe)
    ipr_add_test(colorMixerQmlTests tests/color_mixer_qml_test.cpp)
    target_compile_definitions(colorMixerQmlTests PRIVATE
        IPR_QML_DIRECTORY="${IPR_SOURCE_ROOT}/qml")
    set_tests_properties(colorMixerQmlTests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_CONTROLS_STYLE=Basic")
    ipr_add_test(settingsQmlTests tests/settings_qml_test.cpp)
    target_compile_definitions(settingsQmlTests PRIVATE
        IPR_QML_DIRECTORY="${IPR_SOURCE_ROOT}/qml")
    set_tests_properties(settingsQmlTests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic")
    ipr_add_test(historyQmlTests tests/history_qml_test.cpp)
    target_compile_definitions(historyQmlTests PRIVATE
        IPR_QML_DIRECTORY="${IPR_SOURCE_ROOT}/qml")
    set_tests_properties(historyQmlTests PROPERTIES
        LABELS "unit;history;qml" TIMEOUT 60
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic")
    ipr_add_test(thumbnailRibbonQmlTests tests/thumbnail_ribbon_qml_test.cpp)
    target_compile_definitions(thumbnailRibbonQmlTests PRIVATE
        IPR_QML_DIRECTORY="${IPR_SOURCE_ROOT}/qml")
    set_tests_properties(thumbnailRibbonQmlTests PROPERTIES
        LABELS "unit;thumbnail;qml" TIMEOUT 120
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic")
    ipr_add_test(helpTipQmlTests tests/help_tip_qml_test.cpp)
    target_compile_definitions(helpTipQmlTests PRIVATE
        IPR_QML_DIRECTORY="${IPR_SOURCE_ROOT}/qml")
    set_tests_properties(helpTipQmlTests PROPERTIES
        LABELS "unit;qml" TIMEOUT 60
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic")
    add_executable(noiseQualificationQmlTests tests/noise_qualification_qml_test.cpp)
    target_link_libraries(noiseQualificationQmlTests PRIVATE iprEngine)
    target_compile_definitions(noiseQualificationQmlTests PRIVATE
        IPR_QML_DIRECTORY="${IPR_SOURCE_ROOT}/qml")
    add_test(NAME noiseQualificationQmlTests COMMAND noiseQualificationQmlTests
             ${CMAKE_CURRENT_SOURCE_DIR}/config/noise-laws.json)
    set_tests_properties(noiseQualificationQmlTests PROPERTIES
        LABELS "unit;noise;qml" TIMEOUT 180
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic")
    ipr_add_test(aiActivityQmlTests tests/ai_activity_qml_test.cpp)
    target_compile_definitions(aiActivityQmlTests PRIVATE
        IPR_QML_DIRECTORY="${IPR_SOURCE_ROOT}/qml")
    set_tests_properties(aiActivityQmlTests PROPERTIES
        LABELS "unit;qml" TIMEOUT 60
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic")
    ipr_add_test(assembleQmlTests tests/assemble_qml_test.cpp)
    target_compile_definitions(assembleQmlTests PRIVATE
        IPR_QML_DIRECTORY="${IPR_SOURCE_ROOT}/qml")
    set_tests_properties(assembleQmlTests PROPERTIES
        LABELS "unit;stack;qml" TIMEOUT 120
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic")
    ipr_add_test(retouchQmlTests tests/retouch_qml_test.cpp)
    target_compile_definitions(retouchQmlTests PRIVATE
        IPR_QML_DIRECTORY="${IPR_SOURCE_ROOT}/qml")
    set_tests_properties(retouchQmlTests PROPERTIES
        LABELS "unit;retouch;qml" TIMEOUT 120
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic")
    ipr_add_test(masksQmlTests tests/masks_qml_test.cpp)
    target_compile_definitions(masksQmlTests PRIVATE
        IPR_QML_DIRECTORY="${IPR_SOURCE_ROOT}/qml")
    set_tests_properties(masksQmlTests PROPERTIES
        LABELS "unit;masks;qml" TIMEOUT 120
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic")
    ipr_add_test(geometryQmlTests tests/geometry_qml_test.cpp)
    target_compile_definitions(geometryQmlTests PRIVATE
        IPR_QML_DIRECTORY="${IPR_SOURCE_ROOT}/qml")
    set_tests_properties(geometryQmlTests PROPERTIES
        LABELS "unit;geometry;qml" TIMEOUT 60
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic")
    ipr_add_test(imageViewportQmlTests tests/image_viewport_qml_test.cpp)
    target_compile_definitions(imageViewportQmlTests PRIVATE
        IPR_QML_DIRECTORY="${IPR_SOURCE_ROOT}/qml")
    set_tests_properties(imageViewportQmlTests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic"
        LABELS "unit;viewport;qml")
    ipr_add_test(toneCurveQmlTests tests/tone_curve_qml_test.cpp)
    target_compile_definitions(toneCurveQmlTests PRIVATE
        IPR_QML_DIRECTORY="${IPR_SOURCE_ROOT}/qml")
    set_tests_properties(toneCurveQmlTests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic"
        LABELS "unit;curves;qml")
    ipr_add_test(uiPreferencesTests tests/ui_preferences_test.cpp)
    ipr_add_test(uiPreferencesQmlTests tests/ui_preferences_qml_test.cpp)
    qt_add_resources(uiPreferencesQmlTests ipr_ui_test_qml
        PREFIX "/IPR"
        FILES ${IPR_QML_FILES}
    )
    target_compile_definitions(uiPreferencesQmlTests PRIVATE
        IPR_QML_DIRECTORY="${IPR_SOURCE_ROOT}/qml")
    set_tests_properties(uiPreferencesTests uiPreferencesQmlTests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic")
    if(WIN32)
        add_test(NAME uiPreferencesWindowsStyleTests COMMAND uiPreferencesQmlTests)
        set_tests_properties(uiPreferencesWindowsStyleTests PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Windows"
            LABELS "unit;preferences;qml")
    endif()
    ipr_add_test(rawDecoderTests tests/raw_decoder_test.cpp)
    ipr_add_test(demosaicTests tests/demosaic_test.cpp)
    ipr_add_test(imageImportTests tests/image_import_test.cpp)
    add_executable(damagedFilesTests tests/damaged_files_test.cpp)
    target_link_libraries(damagedFilesTests PRIVATE iprEngine)
    add_test(NAME damagedFilesTests COMMAND damagedFilesTests ${CMAKE_CURRENT_SOURCE_DIR}/profiles/dcp
             ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/lensfun-parity-v1.json)
    set_tests_properties(damagedFilesTests PROPERTIES LABELS "unit;robustness" TIMEOUT 300
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    set_tests_properties(imageImportTests PROPERTIES LABELS "unit;import;pipeline")
    ipr_add_test(rawNormalizationTests tests/raw_normalization_test.cpp)
    target_compile_definitions(rawNormalizationTests PRIVATE IPR_OWN_PROFILE_DIRECTORY="${CMAKE_CURRENT_SOURCE_DIR}/profiles/dcp")
    ipr_add_test(editorRawDevelopmentTests tests/editor_raw_development_test.cpp)
    target_compile_definitions(editorRawDevelopmentTests PRIVATE IPR_OWN_PROFILE_DIRECTORY="${CMAKE_CURRENT_SOURCE_DIR}/profiles/dcp")
    add_executable(editorNeuralTests tests/editor_neural_test.cpp)
    target_link_libraries(editorNeuralTests PRIVATE iprEngine)
    target_compile_definitions(editorNeuralTests PRIVATE IPR_QML_DIRECTORY="${CMAKE_CURRENT_SOURCE_DIR}/src/qml")
    set(IPR_NEURAL_TEST_RAW "" CACHE FILEPATH "Private R6 III RAW for optional editor integration test")
    if(IPR_ENABLE_ONNX_RUNTIME AND IPR_NEURAL_MODEL AND IPR_NEURAL_TEST_RAW)
        add_test(NAME editorNeuralIntegration COMMAND editorNeuralTests "${IPR_NEURAL_TEST_RAW}" "${IPR_NEURAL_MODEL}")
        set_tests_properties(editorNeuralIntegration PROPERTIES LABELS "integration;raw;neural"
            RUN_SERIAL TRUE TIMEOUT 300)
    endif()
    set_tests_properties(editorRawDevelopmentTests PROPERTIES LABELS "unit;raw;settings" TIMEOUT 60)
    ipr_add_test(rawBlackLevelEstimatorTests tests/raw_black_level_estimator_test.cpp)
    ipr_add_test(canonMakernotesTests tests/canon_makernotes_test.cpp)
    ipr_add_test(exifFocalPlaneTests tests/exif_focal_plane_test.cpp)
    set_tests_properties(exifFocalPlaneTests PROPERTIES LABELS "unit;raw;profiles" TIMEOUT 20)
    set_tests_properties(canonMakernotesTests PROPERTIES LABELS "unit;raw;profiles" TIMEOUT 20)
    ipr_add_test(cameraProfileEngineTests tests/camera_profile_engine_test.cpp)
    ipr_add_test(autoWhiteBalanceTests tests/auto_white_balance_test.cpp)
    set_tests_properties(autoWhiteBalanceTests PROPERTIES LABELS "unit;profiles;color" TIMEOUT 30)
    ipr_add_test(gamutMappingTests tests/gamut_mapping_test.cpp)
    set_tests_properties(gamutMappingTests PROPERTIES LABELS "unit;color" TIMEOUT 60)
    ipr_add_test(applicationLogTests tests/application_log_test.cpp)
    set_tests_properties(applicationLogTests PROPERTIES LABELS "unit;app" TIMEOUT 60)
    ipr_add_test(updateCheckTests tests/update_check_test.cpp)
    set_tests_properties(updateCheckTests PROPERTIES LABELS "unit;app" TIMEOUT 60)
    ipr_add_test(preparedProfileCacheTests tests/prepared_profile_cache_test.cpp)
    ipr_add_test(imageCacheControllerTests tests/image_cache_controller_test.cpp)
    ipr_add_test(editorImageCacheTests tests/editor_image_cache_test.cpp)
    set_tests_properties(editorImageCacheTests PROPERTIES LABELS "unit;cache;memory;editor;prefetch" TIMEOUT 30)
    ipr_add_test(editorCullingTests tests/editor_culling_test.cpp)
    ipr_add_test(displayColorTests tests/display_color_test.cpp)
    set_tests_properties(displayColorTests PROPERTIES LABELS "unit;color;display;editor" TIMEOUT 60
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    ipr_add_test(previewAheadTests tests/preview_ahead_test.cpp)
    set_tests_properties(previewAheadTests PROPERTIES LABELS "unit;editor;culling" TIMEOUT 20)
    set_tests_properties(editorCullingTests PROPERTIES LABELS "unit;editor;culling" TIMEOUT 60)
    # Paced by the controller's 500 ms sampling; macOS runners coalesce timers.
    set_tests_properties(imageCacheControllerTests PROPERTIES LABELS "unit;cache;memory;thread" TIMEOUT 60)
    ipr_add_test(thumbnailProviderTests tests/thumbnail_provider_test.cpp)
    ipr_add_test(storageLocationTests tests/storage_location_test.cpp)
    set_tests_properties(storageLocationTests PROPERTIES LABELS "unit;storage;thumbnail" TIMEOUT 20
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    set_tests_properties(thumbnailProviderTests PROPERTIES LABELS "unit;thumbnail;thread" TIMEOUT 20)
    set_tests_properties(preparedProfileCacheTests PROPERTIES LABELS "unit;profiles;cache" TIMEOUT 30)
    set_tests_properties(colorPipelineTests PROPERTIES LABELS "unit;pipeline")
    set_tests_properties(detailProcessingTests PROPERTIES LABELS "unit;pipeline;detail;noise")
    set_tests_properties(imageExportTests PROPERTIES LABELS "unit;export;pipeline")
    set_tests_properties(colorMixerMathTests colorMixerNeutralTests colorMixerQmlTests
        PROPERTIES LABELS "unit;color-mixer")
    set_tests_properties(settingsQmlTests PROPERTIES LABELS "unit;settings;qml")
    set_tests_properties(uiPreferencesTests uiPreferencesQmlTests
        PROPERTIES LABELS "unit;preferences;qml")
    set_tests_properties(rawDecoderTests demosaicTests rawBlackLevelEstimatorTests rawNormalizationTests
        PROPERTIES LABELS "unit;raw")
    set_tests_properties(cameraProfileEngineTests PROPERTIES LABELS "unit;profiles")
endif()

if(BUILD_TESTING AND IPR_ENABLE_LIBRAW)
    # Manual check of the single-RAW noise law against its Python reference.
    add_executable(noiseLawEstimateProbe EXCLUDE_FROM_ALL tests/noise_law_estimate_probe.cpp)
    target_link_libraries(noiseLawEstimateProbe PRIVATE iprEngine)
endif()

if(BUILD_TESTING AND UNIX AND IPR_ENABLE_LIBRAW AND
   LIBRAW_INCLUDE_DIR AND LIBRAW_LIBRARY)
    add_executable(rawProfileIntegrationProbe tests/raw_profile_integration_probe.cpp)
    target_link_libraries(rawProfileIntegrationProbe PRIVATE iprEngine)

    add_executable(whiteBalanceEstimationTest tests/white_balance_estimation_test.cpp)
    target_link_libraries(whiteBalanceEstimationTest PRIVATE iprEngine)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/image/6V1A9933.CR3")
        add_test(
            NAME whiteBalanceEstimationTest
            COMMAND whiteBalanceEstimationTest
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/image/6V1A9933.CR3"
        )
    endif()

    add_executable(rawBlackLevelCorpusProbe tests/raw_black_level_corpus_probe.cpp)
    target_link_libraries(rawBlackLevelCorpusProbe PRIVATE iprEngine)

    add_executable(tonalReferenceComparisonProbe
        tests/tonal_reference_comparison_probe.cpp
    )
    target_link_libraries(tonalReferenceComparisonProbe PRIVATE iprEngine)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/image/6V1A9933.CR3" AND
       EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/image/6V1A9933.jpg")
        add_test(
            NAME tonalReferenceComparisonProbe
            COMMAND tonalReferenceComparisonProbe
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/image/6V1A9933.CR3"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/image/6V1A9933.jpg"
                "${CMAKE_CURRENT_BINARY_DIR}/6V1A9933-auto-wb.jpg"
                "${CMAKE_CURRENT_BINARY_DIR}/6V1A9933-camera-wb.jpg"
        )
        set_tests_properties(tonalReferenceComparisonProbe PROPERTIES TIMEOUT 180)
    endif()
endif()

# Everything is several times slower under the sanitizers.
if(BUILD_TESTING AND IPR_SANITIZERS)
    get_property(tests DIRECTORY PROPERTY TESTS)
    foreach(test IN LISTS tests)
        get_test_property(${test} TIMEOUT timeout)
        if(NOT timeout)
            set(timeout 180)
        endif()
        math(EXPR timeout "${timeout} * 10")
        set_tests_properties(${test} PROPERTIES TIMEOUT ${timeout})
    endforeach()
endif()
