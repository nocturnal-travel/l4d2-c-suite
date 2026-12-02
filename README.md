# L4D2 Suite

Left 4 Dead 2 (32-bit Source Engine / Direct3D 9) 内部研究与娱乐套件，包含 Direct3D 9 ImGui 叠加菜单、ESP 透视、2D 战术雷达、引擎预测、弹道补偿与连跳/全向空中控制模块、Speed。

> [!WARNING]
> **仅限单人离线 / 本地主机测试与逆向学习研究！请务必为游戏添加 `-insecure` 启动项！**
> - 在 Steam 库中右键 **Left 4 Dead 2** → **属性** → **通用** → **启动选项**，填入：`-insecure`
> - 请勿在任何启用了 VAC 保护或公开联机服务器中使用本项目。

![L4D2 Suite Preview](docs/preview.jpg)

## 功能概览

- **Ragebot / Ballistics**：引擎预测（`IPrediction` + `IGameMovement` + `C_TerrorGun::UpdateSpread`）、No-Spread / No-Recoil、霰弹弹丸簇中心补偿、Hitbox 多点扫描与可穿掩体检测、LagComp `tick_count` 对齐、近战 360° 锁敌（精准 Hitbox 测距）、特感灵魂态过滤、空弹夹零延迟换弹与满弹瞬间 **Reload Cancel Q-Q** / 栓狙（`CSniper_AWP` / `CSniper_Scout`）与近战 Q-Q 取消后摇。
- **Anti-Aim / Camera**：服务端偏航/俯仰偏转、完整世界方向无失真 `FixMovement`、第三人称镜头（带防穿墙 Hull Trace）与调试叠加层。
- **Visuals / 2D Radar**：幸存者 / 特感 / Tank / Witch / 普感 / 物资 ESP（边角框、双层血条、骨骼、射线）、地图去雾增亮 / Fullbright、自定义世界 FOV 与持枪 FOV、独立可拖动 2D 雷达。
- **FX & Audio（视听反馈与枪声控制）**：
  - **3D 视觉特效**：近裁剪面防反拉 **3D 霓虹激光弹道**、击杀 **3D 双层冲击波环 + 物理火花粒子炸裂**、**3D 击杀/爆头飘字**、动态准星 X 命中叉、击杀屏幕边缘辉光脉冲、**连杀横幅（`DOUBLE KILL` → `GODLIKE!`）与右上角击杀播报**、视野外特感方向预警箭头以及全局 Rainbow RGB 模式。
  - **零依赖合成音效与关枪声**：内置 44.1kHz 16-bit 内存 WAV 合成器（无需外部音频文件），提供 **Skeet Metallic / Valorant Crystal / Retro Arcade / Heavy Bass** 4 套音效包、连杀五声音阶升调与菜单一键试听；通过 `IEngineSound` VMT Hook 实现 **Mute Gunshots（精准屏蔽全部/仅本地枪声）**，完整保留特感提示音、换弹声与击杀音效。
- **Movement & Speed Engine**：1-tick Bunnyhop、基于 `server.dll` `AirAccelerate` 零掉速圆的全向空中加速（倍速期滚动物理同步）、**Fast Stop 急停**、可选 **Ground Pre-Strafe**、防减速连跳、45° 极速爬梯、EdgeJump、**Silent Auto-Revive（360° 静默极限距离自动拉人）/ Use-Heal Latch（自动维持拉人/打包）/ Instant Swap（结束零帧切回主武器）**、**`CL_Move` 连续多帧倍速引擎（`1.05×`–`8.00×` 小数累加平滑加速，支持热键与常驻）**、**AirStuck 空中定格** 与实时地速遥测。
- **Host Rules（本地主机）**：进程内直写 `server.dll` 的 use 时长 ConVar，医疗包 / 电击器 / 救人 / 弹药包 / 升级包 / 油桶 / 可乐按 **1×–20×** 缩短，关闭或按 DEL 卸载自动还原；菜单实时显示实际生效的 cvar 数量。`CLC_Move` 批处理只能给动作一个批长的提前量、并做 DoubleTap 式爆发，压不动持续计时，详见 [`docs/fastuse-packet-analysis.md`](docs/fastuse-packet-analysis.md)。
- **UI & Config**：Direct3D 9 内部 ImGui 菜单（v1.91.8，含独立 `FX & Audio` 页签）、3 槽位本地 `.ini` 配置读写、模块地址与事件日志面板、一键安全恢复全部 VMT / Trampoline Hook 并卸载。

## 快速使用（推荐单人 `-insecure` 模式）

1. 在 Steam 中为 **Left 4 Dead 2** 设置启动选项：
   ```text
   -insecure
   ```
2. 启动游戏并进入**单人战役**或**本地主机房间**。
3. 从本仓库 **Releases** 页面下载编译好的压缩包（包含 `l4d2_suite.dll` 与 `l4d2_injector.exe`），解压到同一目录，或按下方步骤自行编译。
4. 运行 `l4d2_injector.exe` 注入进 `left4dead2.exe`（需确保两个文件在同一目录）。
5. 使用完毕后按 `DEL` 安全恢复全部 Hook 并卸载 DLL。

### 默认快捷键

| 按键 | 功能 |
| --- | --- |
| `HOME` | 打开 / 关闭主菜单 |
| `DEL` | 安全恢复所有 Hook 并卸载 DLL |
| `F5` | 切换第三人称视角 |
| `F6` | 暂停 / 恢复自瞄模块 |
| `F7` | 开关 Bunnyhop |
| `F8` | 开关 Auto-Strafe |
| `F9` | 开关 EdgeJump（按住左 `Alt` 触发） |
| `Mouse5` | 可选侧键激活自瞄（需在菜单开启 `Alt Key`） |

## 从源码编译

Left 4 Dead 2 是 **32 位 (x86)** 进程，必须使用 **32 位 MinGW-w64 (`i686-w64-mingw32`)** 的 C++20 编译器构建。

### 环境要求
- Windows 10 / 11
- 32 位 MinGW-w64（推荐 `i686-w64-mingw32-g++` / GCC 12+，支持 `-std=c++20`）
- PowerShell 5.1+

### 编译命令
```powershell
# 仅编译 l4d2_suite.dll 和 l4d2_injector.exe
powershell -ExecutionPolicy Bypass -File .\build.ps1

# 编译并自动打包成可直接上传 GitHub Releases 的 release/L4D2-Suite-v2.4-win32.zip
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Package

# 如编译器不在默认路径或 PATH 中，可手动指定 32 位 g++.exe
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Compiler "C:\msys64\mingw32\bin\g++.exe"
```

也可以通过环境变量 `MINGW32_GXX` 指定编译器路径。

## 偏移与版本说明

- `l4d2_sdk_offsets.hpp` 由根目录附带的 `l4d2_sdk_dumper.cpp`（预编译产物：`l4d2_sdk_dumper.exe`）从运行中的 `left4dead2.exe` 自动导出，并与 `src/core/sdk.hpp` 共同基于 **2026-11-27** 实测的 Steam 版 L4D2 `client.dll` / `engine.dll` 构建。
- 如果游戏后续更新导致偏移变化，进入游戏后运行 `l4d2_sdk_dumper.exe` 重新生成 `l4d2_sdk_offsets.hpp`，并同步核对 `src/core/sdk.hpp` 中的常量后重新编译即可。

## 致谢与协议

- 本项目源码基于 [MIT License](LICENSE) 开源。
- 界面使用了 [Dear ImGui](https://github.com/ocornut/imgui)（v1.91.8，MIT License，见 [third_party/imgui/LICENSE.txt](third_party/imgui/LICENSE.txt)）。
