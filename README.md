# L4D2 Suite

Left 4 Dead 2 (32-bit Source Engine / Direct3D 9) 内部研究与娱乐套件，包含 Direct3D 9 ImGui 叠加菜单、ESP 透视、2D 战术雷达、引擎预测、弹道补偿与连跳/全向空中控制模块。

> [!WARNING]
> **仅限单人离线 / 本地主机测试与逆向学习研究！请务必为游戏添加 `-insecure` 启动项！**
> - 在 Steam 库中右键 **Left 4 Dead 2** → **属性** → **通用** → **启动选项**，填入：`-insecure`
> - 请勿在任何启用了 VAC 保护或公开联机服务器中使用本项目。

![L4D2 Suite Preview](docs/preview.jpg)

## 功能概览

- **Ragebot / Ballistics**：引擎预测（`IPrediction` + `IGameMovement` + `C_TerrorGun::UpdateSpread`）、No-Spread / No-Recoil、霰弹弹丸簇中心补偿、Hitbox 多点扫描与可穿掩体检测、LagComp `tick_count` 对齐、近战 360° 锁敌与武器循环辅助。
- **Anti-Aim / Camera**：服务端偏航/俯仰偏转、完整世界方向无失真 `FixMovement`、第三人称镜头（带防穿墙 Hull Trace）与调试叠加层。
- **Visuals / 2D Radar**：幸存者 / 特感 / Tank / Witch / 普感 / 物资 ESP（边角框、双层血条、骨骼、射线）、地图去雾增亮 / Fullbright、自定义世界 FOV 与持枪 FOV、独立可拖动 2D 雷达。
- **Movement**：1-tick Bunnyhop、基于 `server.dll` `AirAccelerate` 零掉速圆的 CS:GO 风格全向空中加速（WASD 甩尾与满速 U 型掉头）、防减速连跳、45° 极速爬梯、EdgeJump 与实时地速遥测。
- **UI & Config**：Direct3D 9 内部 ImGui 菜单（v1.91.8）、3 槽位本地 `.ini` 配置读写、模块地址与事件日志面板、一键安全恢复 Hook 并卸载。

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

## 目录结构

```text
.
├── build.ps1                 # 32 位 MinGW-w64 一键构建与打包脚本
├── l4d2_sdk_offsets.hpp      # L4D2 client.dll / engine.dll RVA 与 NetVar 偏移表
├── docs/
│   └── preview.jpg           # 游戏内实机效果截图
├── src/
│   ├── main.cpp              # DLL 入口与热键线程
│   ├── injector.cpp          # 32 位 LoadLibraryW 注入器
│   ├── core/                 # 类型定义、SDK 解析、配置与 DX9/ClientMode/VClient Hook
│   ├── features/             # 自瞄、预测、散布补偿、穿墙、Anti-Aim、移动、ESP、雷达
│   └── ui/                   # ImGui 菜单与水印绘制
└── third_party/
    └── imgui/                # Dear ImGui v1.91.8 (MIT)
```

## 偏移与版本说明

- `l4d2_sdk_offsets.hpp` 与 `src/core/sdk.hpp` 中的 RVA/偏移基于 **2026-11-27** 实测的 Steam 版 L4D2 `client.dll` / `engine.dll` 构建。
- 如果游戏后续更新导致偏移变化，请更新 `l4d2_sdk_offsets.hpp` 与 `src/core/sdk.hpp` 中对应的偏移常量后再重新编译。

## 致谢与协议

- 本项目源码基于 [MIT License](LICENSE) 开源。
- 界面使用了 [Dear ImGui](https://github.com/ocornut/imgui)（v1.91.8，MIT License，见 [third_party/imgui/LICENSE.txt](third_party/imgui/LICENSE.txt)）。
