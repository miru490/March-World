# March World · 工程中的第三方内容

**源码开发预览 · 0.0.13**　｜　Unreal Engine 5.9.0 · Windows x64

## 源码工程的范围

项目自有游戏实现按 [MIT](LICENSE) 提供。引擎接口调用、构建模块名称和文件路径不授予引擎或第三方库的权利。项目非代码内容见 [资源许可](ASSETS.md)。独立的项目脚本与着色算法、图像、角色轮廓及坐标数据分别适用各自的许可。

- 键帽的距离场与铅笔印字使用 Roboto Bold，纸面和搪瓷编号另用 Droid Sans Fallback。项目对字形做了栅格化、距离场转换与排版。对应 T_Letterpress、T_PierPress、T_Leaf、T_Enamel 四张纹理的第三方字形依原许可和通知处理，项目的自制版式与图案另按资源许可处理。保留 Google、Android Open Source Project 及相关作者署名，见 [Roboto](Notices/ROBOTO_License.txt) 和 [Android](Notices/AndroidOpenSourceProject_License.txt) 的 Apache 2.0 文本。

五个 GLB 中有一件使用 Draco 压缩。工程使用引擎的 Draco 接口，不附解码库源文件或二进制。相关上游原文见 [Draco 1.5.6](Notices/Draco-1.5.6-LICENSE.txt)。

## Unreal Engine

March World uses Unreal® Engine. Unreal® is a trademark or registered trademark of Epic Games, Inc. in the United States of America and elsewhere.

Unreal® Engine, Copyright 1998 – 2027, Epic Games, Inc. All rights reserved.

引擎署名按预定的 2027 年发行年度填写，见主菜单「制作信息」。若实际发行年份改变须再次核准。项目自有代码保留 2026 年版权行。

本项目使用 UE 5.9.0。工程包不含引擎源代码、编辑器、完整安装或随 Windows 游戏提供的库文件。开发者须自行审阅并使用适用的引擎协议。开发者自行生成的应用可能包含引擎、启动器和 WebBrowser 组件。不得依据本项目的 MIT 声明自行推断可拆出引擎组件再分发。

可从 [Epic 引擎协议](https://www.unrealengine.com/eula/unrealengine)、[历史协议](https://www.unrealengine.com/eula/unreal) 与 [适用内容协议](https://www.unrealengine.com/en-US/eula/content) 核对。本版公开标准文本对应 UE 5.9.0、CL 61469031 和 2026 年 12 月 10 日的 [版本协议](https://raw.githubusercontent.com/UnrealEngine/UnrealEngine/5.9.0-release/LICENSE.txt)。须以实际发行主体、该版本获得时提供的协议和另行约定为准。如需分发自行编译的游戏或开发工具，请根据实际功能、所含组件和适用协议核对相应要求。

## 自行构建时保留的通知

下列资料对应本项目在 UE 5.9.0 上构建时的依赖或随附组件，供开发者核对。本工程没有附带 Windows 游戏程序、第三方 DLL、引擎运行字体或引擎内适配的 Eigen 源件。开发者使用自己的引擎构建时，实际入包的版本和组件可能不同。对外分发编译结果前，请核对实际运行库与静态组件、接收者获取对应源码的方式、通知及玩家条款。

[玩家条款样本](Notices/PlayerTerms.md) 供自行构建时参考，不构成对源码下载的接受要求。构建脚本会复制完整通知目录。若生成应用或对外提供其他版本，请另行核对适用的第三方要求。

## 已核游戏构建的字体和图形组件


- 已核的 Windows 游戏容器另有运行字体与其封装。Roboto 系列保留 Google 2011 字体版权，Droid Sans Fallback 保留 Google Corporation © 2006 数字化数据版权。Noto Naskh Arabic UI 保留 Copyright 2013 Google Inc. All Rights Reserved.，Noto Sans Thai 保留 Copyright 2016 Google Inc. All Rights Reserved.。见 [Noto 字体声明](Notices/Noto_License.txt)。各款字体分别核对。
- **Droid Sans Mono 尚待核准。** Digitized data copyright © 2006, Google Corporation. 此件对应 Android 早期字体目录中的同一文件，附 [该目录的原始通知](Notices/Android-2008-fonts-NOTICE.txt)。其内部名称表第 13 项同时载有 Ascender 的使用和复制限制。保留原字体数据和来源记录，适用依据须专门核准。其他字体的条款不自动适用。
- FreeType、HarfBuzz、ICU 与引擎字体各有独立依据。本作的运行目录中保留 FreeType 的 NOTICES.txt。Draco 解码由引擎模块提供，Copyright 2016 The Draco Authors。附 [Draco 1.5.6 的多段许可](Notices/Draco-1.5.6-LICENSE.txt)。GLB 模型及图像不随解码库一并授权。

## 浏览器与运行组件

游戏的离线屏幕由 WebBrowser 组件显示。Windows 包中的 CEF 为 147.0.14，Chromium 为 147.0.7727.138。参阅从本版运行资源取得的 [CEF 许可](Notices/CEF-147-LICENSE.txt) 和 [Chromium 全部署名与许可](Notices/Chromium-147-Credits.html.txt)。后一份保留原 HTML 字节，用文本编辑器离线阅读。安装版中另有指向 128.4.13 的旧元数据，原 Chromium 通知作为历史资料保留。

本工程随附 Chromium、ANGLE、Vulkan Loader、MsQuic、oneTBB、ONNX Runtime 与 ICU 的相关上游文本。实物的 ONNX Runtime 对应提交 3a728b7、上游版本 1.24.3。其 [许可](Notices/ONNXRuntime-1.24.3-LICENSE.txt) 与 [第三方通知](Notices/ONNXRuntime-1.24.3-ThirdPartyNotices.txt) 均按该提交复核。Chromium 内部组件与独立随包文件需要分别判断。SwiftShader、DirectX 着色编译器和签名库、D3DCompiler、DirectML、D3D12Core、DbgHelp、NVIDIA Aftermath 等的版本和实际再分发依据仍需逐项核定。即使游戏默认使用 DX11，也需核对确实随包提供的其他运行组件。

- Microsoft Corporation 的 D3D12Core.dll 对应 Agility SDK 1.619.3，另有 DirectML 1.15.4。请分别核对 [Agility SDK 条款](https://www.nuget.org/packages/Microsoft.Direct3D.D3D12/1.619.3/License) 和 [DirectML 条款](https://www.nuget.org/packages/Microsoft.AI.DirectML/1.15.4/License)。D3D12 调试层未随本游戏提供。DbgHelp 10.0.25291.1000 的具体来源及适用分发依据仍待核实，参见 [微软版本说明](https://learn.microsoft.com/en-us/windows/win32/debug/dbghelp-versions)。
- NVIDIA Nsight Aftermath 2025.5 随附运行组件的用途及条件见 [对应版声明](https://archive.docs.nvidia.com/nsight-aftermath/2025.5/CopyrightAndLicenses/index.html)。适用的 SDK 许可、下游条款和第三方要求仍需确认。此处不提供独立 SDK。

微软 Visual C++ x64 运行库为系统要求，未把本机 System32 下的文件打入游戏。遇到运行库缺失请查看 [玩家说明](PLAY.md)。

## 音效和音频运行库

- 项目制作的 208 个 WAV 适用范围见 [资源许可](ASSETS.md)。Windows 版另含引擎 VREditor/Sounds/UI 的 8 件界面声音，未把它们列为项目自有音效。
- Windows 包内有 Microsoft Corporation 的 xaudio2_9redist.dll，文件版本 1.0.0.1。构建线索与 Microsoft.XAudio2.Redist 1.1.0 一致，完整文件摘要存在差异。待核 [微软组件来源](https://www.nuget.org/packages/Microsoft.XAudio2.Redist/1.1.0) 与 [分发说明](https://learn.microsoft.com/en-us/windows/win32/xaudio2/xaudio2-redistributable) 及实际供应条款。不得把随附文字当成用户已同意。系统的 XAudio2_9.dll、dsound.dll、winmm.dll、mmdevapi.dll 和 avrt.dll 未随包提供。
- Ogg、Vorbis、VorbisFile 随运行版提供。保留原有许可，另补 [Ogg 1.2.2](Notices/Xiph-ogg-1.2.2-COPYING.txt) 与 [Vorbis 1.3.2](Notices/Xiph-vorbis-1.3.2-COPYING.txt) 的版权与分发原文。Opus、Speex 和 libsamplerate 适用各自文本。RtAudio 保留原通知，并附 [5.0.0 许可段](Notices/RtAudio-5.0.0-notice.txt)。
- 游戏主程序内另含三组经球谐编码的 SADIE 空间响应。参见 [Gavin Kearney，约克大学，2016，原始数据库及编码说明](Notices/SADIE-Attribution.txt)。它们与项目的 208 个音效、引擎的 8 件界面声分别计数。
- 另列 Resonance Audio、SADIE、PFFFT、Eigen 以及 RAD Audio、Bink Audio 等音频与数学处理组件。实际链接与通知义务、可能的源码提供义务和独立 SDK 分发条件尚需核对。包含音频模块不意味着游戏使用了麦克风。

### Eigen 对应版本

Windows 版涉及 Eigen 3.4.0 的 Unreal Engine 适配版。对应版本为 Unreal Engine 5.9.0，CL 61469031，提交 3eff67728f3af055923319b71972e86b39cc77bd。请对照该版本的 [Eigen 目录](https://github.com/UnrealEngine/UnrealEngine/tree/5.9.0-release/Engine/Source/ThirdParty/Eigen) 与 [配套依赖清单](https://github.com/UnrealEngine/UnrealEngine/blob/5.9.0-release/Engine/Build/Commit.gitdeps.xml)。相关受覆盖文件按随附 [Mozilla Public License 2.0](Notices/Eigen_v3.4.0.license) 处理。上述地址用于版本定位，尚待核实接收人能否实际取得完整的相应源码。发行前需落实适用的提供途径和通知。

## 其他库与致谢

以下材料根据游戏的链接输入及实际版本线索提供。构建中列出的库不一定在每次运行时被调用。是否修改过库、是否需另行提供源码及其余适用条件待核。各库的条款与项目自有代码分开。

构建依赖中列有 libwebsockets。为保留对应项目的致谢，附录其声明。链接输入本身不能证明具体功能在运行中启用。

March World is based in part on the work of the libwebsockets project (https://libwebsockets.org).

This software is based in part on the work of the Independent JPEG Group.

This product includes software developed by the OpenSSL Project for use in the OpenSSL Toolkit (https://www.openssl.org/).

This product includes cryptographic software written by Eric Young (eay@cryptsoft.com).

This product includes software written by Tim Hudson (tjh@cryptsoft.com).

请一并查看 [libwebsockets 3.0.0 的完整许可及静态链接例外](Notices/libwebsockets-3.0.0-LICENSE.txt)、[OpenSSL 1.1.1t](Notices/OpenSSL-1.1.1t-LICENSE.txt)、[libjpeg-turbo 3.0.0](Notices/libjpeg-turbo-3.0.0-LICENSE.txt) 和 [IJG 原文](Notices/libjpeg-turbo-3.0.0-IJG.txt)。另附网络、图像、视频和数学库的具体版本文本，包含相应作者、专利及免责声明。上游许可请按各自实际版本核准。

## 图形接口、几何与分配器

- NVAPI 库与头文件分别保留 [NVIDIA 库声明](Notices/NVAPI-v615-Library.txt) 和 [配套头版权与许可](Notices/NVAPI-v615-Headers.txt)。这两份通知不涵盖独立的 Aftermath SDK。
- MikkTSpace 由 Morten S. Mikkelsen 开发。参见 [MikkTSpace 声明](Notices/MikkTSpace_License.txt)。
- 保留 libpas 适配层的 2023、2023–2024、2025 年声明。其 WebKit 派生部分与引擎适配层的来源和通知范围仍须分别核准。
- Intel 图形扩展头部标注 Copyright (C) 2025 Intel Corporation 和 MIT。此标记只说明所查头文件，未用作编译库的独立授权。Intel ITT 构建输入与随装的旧许可文本存在年份差异，具体适用范围另核。

## 随附通知索引

本工程保留 61 份许可、版权或署名材料，便于在自己的环境复编时逐项核对。以下资料没有赋予对引擎、第三方软件、字库或素材的额外许可。

- [AMD-AGS-6.0.1-LICENSE.txt](Notices/AMD-AGS-6.0.1-LICENSE.txt)
- [Android-2008-fonts-NOTICE.txt](Notices/Android-2008-fonts-NOTICE.txt)
- [AndroidOpenSourceProject_License.txt](Notices/AndroidOpenSourceProject_License.txt)
- [BLAKE3-1.3.1-LICENSE.txt](Notices/BLAKE3-1.3.1-LICENSE.txt)
- [CEF-147-LICENSE.txt](Notices/CEF-147-LICENSE.txt)
- [CEF3_Chromium_License.txt](Notices/CEF3_Chromium_License.txt)
- [Chromium-147-ANGLE-LICENSE.txt](Notices/Chromium-147-ANGLE-LICENSE.txt)
- [Chromium-147-Credits.html.txt](Notices/Chromium-147-Credits.html.txt)
- [Chromium-147-LICENSE.txt](Notices/Chromium-147-LICENSE.txt)
- [Chromium-147-Source-Notes.txt](Notices/Chromium-147-Source-Notes.txt)
- [Draco-1.5.6-LICENSE.txt](Notices/Draco-1.5.6-LICENSE.txt)
- [Eigen_v3.4.0.license](Notices/Eigen_v3.4.0.license)
- [Freetype2.14.1_License.TXT](Notices/Freetype2.14.1_License.TXT)
- [Harfbuzz_v12.2.0.license](Notices/Harfbuzz_v12.2.0.license)
- [ICU-78.1-LICENSE.txt](Notices/ICU-78.1-LICENSE.txt)
- [Imath-3.2.2-LICENSE.txt](Notices/Imath-3.2.2-LICENSE.txt)
- [Libsamplerate_License.txt](Notices/Libsamplerate_License.txt)
- [MSQuic-2.2.0-LICENSE.txt](Notices/MSQuic-2.2.0-LICENSE.txt)
- [MSQuic-2.2.0-ThirdPartyNotices.txt](Notices/MSQuic-2.2.0-ThirdPartyNotices.txt)
- [Noto_License.txt](Notices/Noto_License.txt)
- [ONNXRuntime-1.24.3-LICENSE.txt](Notices/ONNXRuntime-1.24.3-LICENSE.txt)
- [ONNXRuntime-1.24.3-ThirdPartyNotices.txt](Notices/ONNXRuntime-1.24.3-ThirdPartyNotices.txt)
- [OggVorbis1.2.0_License.txt](Notices/OggVorbis1.2.0_License.txt)
- [OpenEXR-3.4.3-LICENSE.txt](Notices/OpenEXR-3.4.3-LICENSE.txt)
- [OpenJPH-0.24.0-LICENSE.txt](Notices/OpenJPH-0.24.0-LICENSE.txt)
- [OpenSSL-1.1.1t-LICENSE.txt](Notices/OpenSSL-1.1.1t-LICENSE.txt)
- [Opus_License.txt](Notices/Opus_License.txt)
- [ROBOTO_License.txt](Notices/ROBOTO_License.txt)
- [ResonanceAudio.txt](Notices/ResonanceAudio.txt)
- [RtAudio-5.0.0-notice.txt](Notices/RtAudio-5.0.0-notice.txt)
- [RtAudio_License.txt](Notices/RtAudio_License.txt)
- [SADIE-Attribution.txt](Notices/SADIE-Attribution.txt)
- [SADIE.txt](Notices/SADIE.txt)
- [VorbisQualityImprovements_License.txt](Notices/VorbisQualityImprovements_License.txt)
- [Vulkan-Loader-1.4.345-LICENSE.txt](Notices/Vulkan-Loader-1.4.345-LICENSE.txt)
- [Xiph-ogg-1.2.2-COPYING.txt](Notices/Xiph-ogg-1.2.2-COPYING.txt)
- [Xiph-vorbis-1.3.2-COPYING.txt](Notices/Xiph-vorbis-1.3.2-COPYING.txt)
- [Zlib_License.txt](Notices/Zlib_License.txt)
- [libcurl-8.17.0-COPYING.txt](Notices/libcurl-8.17.0-COPYING.txt)
- [libjpeg-turbo-3.0.0-IJG.txt](Notices/libjpeg-turbo-3.0.0-IJG.txt)
- [libjpeg-turbo-3.0.0-LICENSE.txt](Notices/libjpeg-turbo-3.0.0-LICENSE.txt)
- [libpng-1.6.44-LICENSE.txt](Notices/libpng-1.6.44-LICENSE.txt)
- [libtiff-4.2.0-COPYRIGHT.txt](Notices/libtiff-4.2.0-COPYRIGHT.txt)
- [libvpx-1.14.1-AUTHORS.txt](Notices/libvpx-1.14.1-AUTHORS.txt)
- [libvpx-1.14.1-LICENSE.txt](Notices/libvpx-1.14.1-LICENSE.txt)
- [libvpx-1.14.1-PATENTS.txt](Notices/libvpx-1.14.1-PATENTS.txt)
- [libwebm-1.0.0.27-LICENSE.txt](Notices/libwebm-1.0.0.27-LICENSE.txt)
- [libwebm-1.0.0.27-PATENTS.txt](Notices/libwebm-1.0.0.27-PATENTS.txt)
- [libwebsockets-3.0.0-LICENSE.txt](Notices/libwebsockets-3.0.0-LICENSE.txt)
- [nghttp2-1.64.0-COPYING.txt](Notices/nghttp2-1.64.0-COPYING.txt)
- [oneTBB-2022.3.0-LICENSE.txt](Notices/oneTBB-2022.3.0-LICENSE.txt)
- [oneTBB-2022.3.0-third-party-programs.txt](Notices/oneTBB-2022.3.0-third-party-programs.txt)
- [openapv-0.2.0.1-LICENSE.txt](Notices/openapv-0.2.0.1-LICENSE.txt)
- [pffft-notice.txt](Notices/pffft-notice.txt)
- [speex_resampler-notice.txt](Notices/speex_resampler-notice.txt)
- [MikkTSpace_License.txt](Notices/MikkTSpace_License.txt)
- [NVAPI-v615-Headers.txt](Notices/NVAPI-v615-Headers.txt)
- [NVAPI-v615-Library.txt](Notices/NVAPI-v615-Library.txt)
- [libpas-UE-2023-2024.txt](Notices/libpas-UE-2023-2024.txt)
- [libpas-UE-2023.txt](Notices/libpas-UE-2023.txt)
- [libpas-UE-2025.txt](Notices/libpas-UE-2025.txt)
