cmake_minimum_required(VERSION 3.19)
project(WeMPlayer LANGUAGES CXX)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Widgets)

qt_standard_project_setup()

qt_add_executable(WeMPlayer
    WIN32 MACOSX_BUNDLE
    main.cpp
    wemainwindow.cpp
    wemainwindow.h
    wemainwindow.ui
    weavcodechandler.h weavcodechandler.cpp
    wethreadsafequeue.h
)

target_link_libraries(WeMPlayer
    PRIVATE
        Qt::Core
        Qt::Widgets
)

if(WIN32 AND MINGW)
    set(ffmpeg_root "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/win/libFFMPEG")

    target_include_directories(WeMPlayer PRIVATE "${ffmpeg_root}/include")
    target_link_libraries(WeMPlayer PRIVATE
        "${ffmpeg_root}/lib/libavcodec.dll.a"
        "${ffmpeg_root}/lib/libavdevice.dll.a"
        "${ffmpeg_root}/lib/libavfilter.dll.a"
        "${ffmpeg_root}/lib/libavformat.dll.a"
        "${ffmpeg_root}/lib/libavutil.dll.a"
        "${ffmpeg_root}/lib/libswresample.dll.a"
        "${ffmpeg_root}/lib/libswscale.dll.a"
    )

    set(ffmpeg_runtime_libraries
        "${ffmpeg_root}/bin/avcodec-63.dll"
        "${ffmpeg_root}/bin/avdevice-63.dll"
        "${ffmpeg_root}/bin/avfilter-12.dll"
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
