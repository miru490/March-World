# March World（《世界》）

**源码开发预览 · 0.0.13**　｜　Unreal Engine 5.9.0 · Windows x64

在寝室里拆下一把木椅，把木料做成门板、轴和轮子。再用铜制作电机，试试两只轮子分别通电时，木车会往哪里走。

这是一款开发中的单机创造游戏。你可以改变身体大小，在寝室搭起机械装置，用一块木头压下键盘，再走过屏幕去书房。

**这次免费公开可编译的游戏工程。** 可以直接克隆本仓库，或从 [Releases](https://github.com/miru490/March-World/releases) 下载带校验值的工程压缩包。首次游玩需要在 Windows 上自行编译。工程根目录包含本页和 `WorldUE.uproject`。

> 这个版本保留了开发阶段的游戏菜单提示。“本地候选”和“请勿外发”指当时的运行包。本仓库的代码、素材许可见下文。这里没有发布已编译的 Windows 游戏。

构建后在主菜单按 **V** 体验示例车，或按 **N** 从一间空白寝室开始。

[构建脚本](Build-World.ps1) · [首次游玩](PLAY.md) · [自制电动车](Vehicle.md) · [接线图](Controls.svg)

## 先看许可范围

March World 是个人项目，公开署名为 March World。

| 内容 | 适用范围 |
|---|---|
| 项目自有游戏代码 | [MIT](LICENSE)，保留 2026 March World 版权行 |
| 角色、模型、声音、场景、示例和图示 | [项目资源许可](ASSETS.md) 及 [逐件资源清单](MANIFEST-RESOURCES.csv)。适用范围内可以随本工程提供可提取原件、随游戏分发、学习及本地修改。其他用途另行许可 |
| 字形、引擎、库及其他第三方内容 | 各自的条款，见 [第三方说明](THIRD_PARTY.md) 与 [通知目录](Notices/) |

本仓库的 MIT 许可适用于项目自有游戏代码。请在转发工程或使用素材前阅读上表中对应的许可。

## 环境

- Windows x64，已安装 Unreal Engine **5.9.0** 的 Win64 编辑器与打包工具。自行取得适用版本并完成许可与安装。工程不包含引擎源码、引擎程序或付费插件。
- Visual Studio C++ 游戏开发工作负载或等效 MSVC C++ 构建工具、Windows SDK。构建机使用 MSVC 14.50.35741 与 SDK 10.0.26100.0。这是实测组合，尚未确定最低配置。
- 使用 UE 自带的 .NET、UnrealBuildTool、AutomationTool、Enhanced Input、Procedural Mesh Component、WebBrowser / CEF 以及 Interchange 的 Draco 模块。Win64 文件选择器由系统 Comdlg32 提供。默认 DirectX 11，着色器目标 SM5。请保留安装版引擎的对应模块及 Win64 库。项目不依赖 Python、内部工位、共享盘或远程服务。

## 解压和编译

将源码完整解压或检出到一个可写的新目录。PowerShell 7 进入含 WorldUE.uproject 的目录，按本机路径修改下例的引擎根与空输出目录。引擎根的下一级是 Engine。为避免老版本工具的路径长度问题，建议目录层级较浅。

~~~powershell
./Build-World.ps1 -Engine "$env:ProgramFiles\Epic Games\UE_5.9" -Output "$HOME\World Output"
~~~

脚本先构建 WorldUEEditor Win64 Development，再用 BuildCookRun 构建 WorldUE Win64 Shipping、烘焙地图、暂存、生成 Pak 与 IoStore。结束后双击控制台最后一行指向的 WorldUE.exe。一般在输出目录的 Windows 子目录。若上级目录已名为 Windows 或 Win64，UE 也可能直接归档到输出根，脚本会核实实际位置。没有提供本机编译缓存。首次处理着色器可能较久。内存吃紧时使用 -Jobs 2。保留控制台首个报错，先核对安装组件、可写权限与磁盘空间。脚本不会清空旧输出。

**中文目录。** 若源码或输出路径有中文等非 ASCII 字符，脚本会自动在短英文临时目录构建，保留原始源码路径，并把 Windows 复制到指定输出。这样可避开部分 MSVC 预编译头响应文件对中文的解析问题。默认使用当前用户的临时目录。如果临时目录本身含中文，请通过 -ScratchRoot 指定一个本地可写的短英文路径。临时目录只复制编译所需的项目输入。构建位置印在控制台，完成后保留以供查错。临时项目与原件不自动同步。再次修改后请从原目录重跑脚本并指定空输出。若要手动调用引擎构建或打开编辑器，请优先在短英文目录解压，空格可保留。

只编译编辑器目标时，也可从 PowerShell 执行下列命令，然后打开项目，在“独立游戏”中运行。正式复现路径以 Windows 游戏目标为准。不要直接以书房地图开始游戏。

~~~powershell
$engine = "$env:ProgramFiles\Epic Games\UE_5.9"
$project = (Resolve-Path ./WorldUE.uproject).Path
& "$engine\Engine\Build\BatchFiles\Build.bat" WorldUEEditor Win64 Development "-Project=$project" -WaitMutex
& "$engine\Engine\Binaries\Win64\UnrealEditor.exe" $project -game -windowed
~~~

## 第一次运行

在脚本最后输出的目录运行最外层的 `WorldUE.exe`。主菜单按 **N** 新建空白寝室，按 **V** 复制一辆木车到独立世界。首次没有进度时，按回车新建。有进度后回车继续最近保存的世界。空手在寝室时，N 和 V 用于调整视角。具体开车与保存按法见 [PLAY.md](PLAY.md)。

默认进度目录为 `%LOCALAPPDATA%\MarchWorld\Worlds\Player`。若要隔离开发测试，可在启动游戏的进程中设置 `MARCH_WORLD_PROFILE`，仅用 1 至 36 个英文字母、数字或下划线。程序在 Worlds 下用 User_ 加配置名开独立目录。该变量不能指定路径。备份时退出游戏，保留完整配置目录。

## 工程中有什么

- `Source/` 包含本项目的 Game、Editor 目标规则、WorldUE 模块与实现。根脚本只指定这个项目。打包与烘焙由开发者自己安装的 UE 工具执行。
- `Content/` 保留两房地图、场景数据、三月、离线屏幕、示例和 208 份现成音效。游戏从 NorthWindow 开始，解锁后进入 SixthRoom。编辑器与打包游戏都需要 `Content/March/MarchFull10.bin`。音效播放使用 UE 公开接口，无需安装音效制作工具。
- `Samples/` 包含五个 GLB。Ctrl+O 从本机导入摆件，保存的是关联和摆放数据。玩家在游戏内组合与保存作品，工程没有将作品生成为独立程序的命令。
- `Build-World.ps1` 会把项目说明、[运行条款样本](Notices/PlayerTerms.md) 和 Notices 一并复制到构建输出，供自行构建时核对。对外提供编译结果时，要按实际使用的引擎版本和随附组件核准许可、通知、对应源码及玩家条款。随附样本没有生效或接受记录。

## 文件完整性

[工程清单](MANIFEST-SOURCE.csv) 逐件列出本次工程快照的路径、字节数和 SHA-256，不含清单自身。清单对应当前快照，本地修改后差异属于预期。保留 `.gitattributes` 的字节规则。请勿将示例模板、资源文件、上游通知或游戏文本批量转换行尾。模板的内部序号和完整性检查也需要保留。构建输出、存档、缓存和个人导入信息不纳入工程。

本次源码公开版保留了 OPEN03-R2 的全部构建输入和构建脚本。在一台已安装开发工具的 Windows 设备上验证过该游戏版本，尚未确定最低配置或其他机器的兼容性。


## 反馈与已知问题

木车转向后有时会偏航，停车后的轮轴角度可能影响下一次起步。GLB 导入目前用于展示。大型装置和不同硬件的表现仍需要更多验证。

欢迎在 [Issues](https://github.com/miru490/March-World/issues) 记录问题。请写明版本、从哪个场景开始、最后几步操作、预期和实际结果。附图前请遮住本机路径、账号和个人信息。
