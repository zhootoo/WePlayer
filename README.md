# WeMPlayer

基于 Qt Widgets、FFmpeg 和 OpenGL 的本地音视频播放器，基于之前所做的项目进行技术复盘回忆所做，本项目目的为个人技术复盘用。

## 使用

打开文件或将一个本地媒体文件拖入窗口即可播放；也可以运行 `WeMPlayer.exe <文件路径>`。

| 操作 | 快捷键 |
| --- | --- |
| 打开文件 | Ctrl+O |
| 播放 / 暂停 | 空格 |
| 后退 / 前进 10 秒 | 左 / 右方向键 |
| 调整音量 | 上 / 下方向键 |
| 静音 | M |
| 全屏 / 退出全屏 | F11 / Esc |

进度条支持拖动定位；暂停时定位会显示目标画面并保持暂停。停止后再次播放、播放结束后再次播放均从头开始。双击画面也可切换全屏。

## 构建

需要 CMake 3.22+、C++17，以及 Qt 6.5+ 的 Widgets、Multimedia、OpenGL、Quick 模块。测试另外需要 Qt Test 和可在 PATH 中找到的 FFmpeg 命令行工具。

Windows 默认使用 MinGW 和 `thirdparty/win/libFFMPEG` 中的 FFmpeg。请使用与 Qt 匹配的 MinGW，并将 Qt 和编译器的 bin 目录加入 PATH。例如本机：

```powershell
$env:PATH = 'D:\Qt\Tools\mingw1310_64\bin;D:\Qt\6.8.3\mingw_64\bin;' + $env:PATH
& 'D:\Qt\Tools\CMake_64\bin\cmake.exe' -S . -B build/local -G 'MinGW Makefiles' -DCMAKE_PREFIX_PATH=D:/Qt/6.8.3/mingw_64 -DCMAKE_BUILD_TYPE=Debug
& 'D:\Qt\Tools\CMake_64\bin\cmake.exe' --build build/local -j 4
& 'D:\Qt\Tools\CMake_64\bin\ctest.exe' --test-dir build/local --output-on-failure
```

仅构建播放器时可配置 `-DBUILD_TESTING=OFF`。其他平台通过 pkg-config 查找 FFmpeg；Windows MSVC 需要自行提供匹配的 FFmpeg 开发包。

构建目录运行需要 Qt 的 bin 在 PATH 中。生成可直接运行的部署目录：

```powershell
& 'D:\Qt\Tools\CMake_64\bin\cmake.exe' --install build/local --prefix "$PWD/build/package"
```

OpenGL 画面需要支持 OpenGL 3.3 的显卡驱动。有音轨的文件需要可用的音频输出设备；纯视频不需要音频设备。

播放器在 Windows 和 Linux 上默认启用 Qt Quick 的 `threaded` 渲染循环，已有的 `QSG_RENDER_LOOP` 设置优先。macOS 使用 Qt 对 OpenGL 的默认渲染循环。

## 架构

| 类 | 职责 | 使用线程 |
| --- | --- | --- |
| `WeMainWindow` | 创建控件、绑定操作、显示播放状态 | 界面线程 |
| `WePlayerController` | 播放状态、暂停/定位、时钟推进、视频调度 | 界面线程 |
| `WeMediaPipeline` | 三个工作线程的生命周期、有界队列、定位消息和代次隔离 | 界面线程管理，工作线程执行 |
| `WeMediaSource` | 文件打开、轨道选择、解码器初始化、读取与定位 | 读取线程 |
| `WeMediaDecoder` | 统一 FFmpeg 送包/收帧、EAGAIN 重试与缓存刷新 | 对应解码线程 |
| `WeVideoDecoder` / `WeAudioDecoder` | YUV 转换 / PCM 重采样与定位裁剪 | 视频 / 音频解码线程 |
| `WeAudioOutput` | 音频设备、部分写入、静音补齐、音频主时钟 | 界面线程 |
| `WeGLVideoWidget` | 接收待显示的共享视频帧，调度 Qt Quick 更新 | 界面线程 |
| `WeGLVideoWidget::VideoRenderer` | 同步帧引用、上传 YUV 纹理、将画面按比例绘入 FBO | Qt Quick 渲染线程（`threaded` 模式） |

从 `WePlayerController::open()` 开始阅读主流程；线程与队列逻辑在 `WeMediaPipeline`，FFmpeg 细节集中在媒体源和解码器中。`wemediatypes.h` 定义跨线程传递的独立数据，`weffmpegutils.h` 封装资源释放和错误检查。

- 读取线程独占 `AVFormatContext`，完成打开、探测、读取与定位，向各自的有界 Packet 队列分发音视频数据。
- 视频解码线程独占视频解码器和缩放上下文，生成独立持有的 YUV420P 帧。Qt 界面线程按时钟提交待显示帧。视频区由嵌入 Widgets 的 `QQuickWindow` 承载，Qt Quick 调用 FBO Renderer 完成纹理上传、颜色转换和绘制。
- 音频解码线程独占音频解码器和重采样上下文，生成设备支持的 PCM；界面线程通过 `QAudioSink` 输出，处理部分写入和设备错误。
- 音频输出的已播放样本时间作为主时钟；没有音频或音频已结束时使用单调时钟。暂停时暂停输出和时钟，队列背压限制预解码量。
- 定位通过播放代次淘汰旧 Packet、画面和 PCM。读取线程定位到关键帧，各解码线程刷新自身解码器，丢弃或裁剪目标之前的输出。
- 停止、换文件和析构均关闭队列、唤醒等待者、回收所有工作线程，再释放解码资源；不使用 detached 线程。

`WePlayerController::open()` 是异步入口。通过 `stateChanged`、`durationChanged`、`positionChanged`、`frameReady`、`errorOccurred` 和 `playbackFinished` 接收结果。控制接口在 Qt 界面线程调用；时间变量用 `Ms` / `Us` 后缀标明毫秒和微秒，定位代次统一命名为 `generation`。

控制器由 `WeAVCodecHandler` 重命名为 `WePlayerController`；未使用的旧初始化、路径设置和播放包装接口已移除。调用方直接使用 `open()`、`play()`、`pause()`、`stop()`、`seek()`。界面按创建、绑定、状态更新分别拆分函数，OpenGL 按资源初始化、纹理上传、颜色转换和绘制分别拆分函数。源码格式由根目录 `.clang-format` 统一。

## 测试

Qt Test 自动生成带 B 帧的视频、音视频、纯音频、非零时间戳及奇数尺寸素材，覆盖暂停定位、恢复、停止重播、EOF 排空、连续定位与换文件、失败恢复、拖放、快捷键、队列关闭与背压，以及 OpenGL 实际像素和黑边。音频测试在没有输出设备时跳过；OpenGL 测试需要桌面图形环境。若源码根目录有 `test.mp4`，还会验证该本地素材。
