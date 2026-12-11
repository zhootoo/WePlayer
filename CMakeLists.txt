cmake_minimum_required(VERSION 3.22)
project(WeMPlayer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Qt6 6.5 REQUIRED COMPONENTS Core Widgets Multimedia OpenGL OpenGLWidgets)

qt_standard_project_setup()

add_library(WeMedia STATIC
    weplayercontroller.h weplayercontroller.cpp
    wemediatypes.h weffmpegutils.h
    wemediasource.h wemediasource.cpp
    wemediadecoder.h wemediadecoder.cpp
    wemediapipeline.h wemediapipeline.cpp
    weaudiooutput.h weaudiooutput.cpp
    wevideowidget.h wevideowidget.cpp
    wethreadsafequeue.h
)
target_include_directories(WeMedia PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(WeMedia PUBLIC Qt::Core Qt::Widgets Qt::Multimedia Qt::OpenGL Qt::OpenGLWidgets)

qt_add_executable(WeMPlayer
    WIN32 MACOSX_BUNDLE
    main.cpp
    wemainwindow.cpp
    wemainwindow.h
)

target_link_libraries(WeMPlayer
    PRIVATE
        WeMedia
)

if(WIN32 AND MINGW)
    set(ffmpeg_root "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/win/libFFMPEG")

    target_include_directories(WeMedia PRIVATE "${ffmpeg_root}/include")
    target_link_libraries(WeMedia PRIVATE
        "${ffmpeg_root}/lib/libavcodec.dll.a"
        "${ffmpeg_root}/lib/libavformat.dll.a"
        "${ffmpeg_root}/lib/libavutil.dll.a"
        "${ffmpeg_root}/lib/libswresample.dll.a"
        "${ffmpeg_root}/lib/libswscale.dll.a"
    )

    set(ffmpeg_runtime_libraries
        "${ffmpeg_root}/bin/avcodec-63.dll"
        "${ffmpeg_root}/bin/avformat-63.dll"
        "${ffmpeg_root}/bin/avutil-61.dll"
        "${ffmpeg_root}/bin/swresample-7.dll"
        "${ffmpeg_root}/bin/swscale-10.dll"
    )
    add_custom_command(TARGET WeMPlayer POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            ${ffmpeg_runtime_libraries} "$<TARGET_FILE_DIR:WeMPlayer>"
        VERBATIM
    )
    install(FILES ${ffmpeg_runtime_libraries} "${ffmpeg_root}/LICENSE.txt"
        DESTINATION "${CMAKE_INSTALL_BINDIR}"
    )
endif()

if(NOT (WIN32 AND MINGW))
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavcodec libavformat libavutil libswresample libswscale)
    target_link_libraries(WeMedia PRIVATE PkgConfig::FFMPEG)
endif()

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Test)
    qt_add_executable(WePlayerTests tests/playbacktest.cpp wemainwindow.cpp wemainwindow.h)
    target_link_libraries(WePlayerTests PRIVATE WeMedia Qt::Test)
    target_compile_definitions(WePlayerTests PRIVATE JCM_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME playback COMMAND WePlayerTests -o -,txt)
    set_tests_properties(playback PROPERTIES TIMEOUT 90)
    if(WIN32)
        set_tests_properties(playback PROPERTIES ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>;PATH=path_list_prepend:${ffmpeg_root}/bin")
    endif()
endif()

install(TARGETS WeMPlayer
    BUNDLE DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

qt_generate_deploy_app_script(
    TARGET WeMPlayer
    OUTPUT_SCRIPT deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR
)
install(SCRIPT ${deploy_script})
