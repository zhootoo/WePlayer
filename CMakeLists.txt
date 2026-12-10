cmake_minimum_required(VERSION 3.19)
project(JCMPlayer LANGUAGES CXX)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Widgets)

qt_standard_project_setup()

qt_add_executable(JCMPlayer
    WIN32 MACOSX_BUNDLE
    main.cpp
    jcmainwindow.cpp
    jcmainwindow.h
    jcmainwindow.ui
    jcavcodechandler.h jcavcodechandler.cpp
)

target_link_libraries(JCMPlayer
    PRIVATE
        Qt::Core
        Qt::Widgets
)

if(WIN32 AND MINGW)
    set(ffmpeg_root "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/win/libFFMPEG")

    target_include_directories(JCMPlayer PRIVATE "${ffmpeg_root}/include")
    target_link_libraries(JCMPlayer PRIVATE
        "${ffmpeg_root}/lib/libavformat.dll.a"
        "${ffmpeg_root}/lib/libavcodec.dll.a"
        "${ffmpeg_root}/lib/libavutil.dll.a"
    )

    # avcodec also loads swresample, even when JCMPlayer only calls avcodec.
    set(ffmpeg_runtime_libraries
        "${ffmpeg_root}/bin/avformat-63.dll"
        "${ffmpeg_root}/bin/avcodec-63.dll"
        "${ffmpeg_root}/bin/avutil-61.dll"
        "${ffmpeg_root}/bin/swresample-7.dll"
    )
    add_custom_command(TARGET JCMPlayer POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            ${ffmpeg_runtime_libraries} "$<TARGET_FILE_DIR:JCMPlayer>"
        VERBATIM
    )
    install(FILES ${ffmpeg_runtime_libraries} "${ffmpeg_root}/LICENSE.txt"
        DESTINATION "${CMAKE_INSTALL_BINDIR}"
    )
endif()

install(TARGETS JCMPlayer
    BUNDLE DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

qt_generate_deploy_app_script(
    TARGET JCMPlayer
    OUTPUT_SCRIPT deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR
)
install(SCRIPT ${deploy_script})
