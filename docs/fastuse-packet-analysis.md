# FastUse / FastShoot：发包批处理能做什么，主机侧怎么做到"暴力"

记录日期 2026-12-01。对应实现：`src/features/fastuse.cpp`（HOST RULES / Fast Use）。

## 结论

- **CLC_Move 多命令批处理（发包）不是"多发几个包"这么简单**：服务器对批内每条 usercmd 都会把 `gpGlobals->curtime` 设为 `m_nTickBase * TICK_INTERVAL` 并跑一次 `PostThink`，所以批内时钟是逐 tick 前进的。
- **但批的起点被 `AdjustPlayerTimeBase()` 回拨**：单机 `maxClients == 1` 时 `m_nTickBase = tickcount - numcmds + simTicksThisFrame`，整批从"服务器当前 tick 往前数 numcmds"开始、结束时正好对齐服务器 tick。批内扫过的是**已经过去的服务器时间**，不是未来时间。
- 净效果：
  - 移动：每条命令跑一次完整移动模拟 → N 倍位移，这就是 Speed。
  - 治疗/救援：进度条起点若落在批内第一条命令，最多提前一个批长（15 tick ≈ 0.5s）；之后每帧时钟终点仍是服务器时间，**持续时长不变**。
  - 射击：冷却按扫过的时钟判定，一批内可以在冷却到点后补射多发（DoubleTap 爆发）；批末冷却被推到当前时间之后，持续 DPS 仍受真实冷却约束。每包命令数受 `sv_maxusrcmdprocessticks` 限制（L4D2 常见 24）。
- 所以想持续 5×/20× 的 FastUse，只能改服务端规则：本机 listen server 进程内直写 ConVar / netprop，或自管服务器插件。

## 批处理的时间线（Source 2013 `CPlayerMove::RunCommand`）

```cpp
const float playerCurTime = player->m_nTickBase * TICK_INTERVAL;
gpGlobals->curtime  = playerCurTime;
gpGlobals->frametime = playerFrameTime;
...
RunPreThink(player); RunThink(player, TICK_INTERVAL);
SetupMove(...); g_pGameMovement->ProcessMovement(...); FinishMove(...);
RunPostThink(player);          // -> player->PostThink() -> ItemPostFrame() 武器判定
...
player->m_nTickBase++;
```

- `RunPostThink` 每条命令都执行，所以武器 `CanPrimaryAttack()` 在批内每个 tick 都有机会通过。
- `AdjustPlayerTimeBase(numcmds)` 在整批开始前执行，把 tickbase 锚定到"批结束后 = 服务器 tick"。批内时钟从过去扫到现在，不会扫到未来。
- 因此：
  - `m_flProgressBarStartTime` 若在批首命令设置，最多比真实时间早 `numcmds * tick`；完成条件 `curtime >= start + duration` 的绝对时间只提前这么多。
  - `m_flNextPrimaryAttack` 在批内可被多次跨越（爆发），但最后一次射击会把冷却设到批末时钟之后，下一批要等真实冷却。

## 三条真正能加速的路线

### A. 主机侧 ConVar 直写（已实现）

本机 listen server 的 `server.dll` 与客户端同进程，共用 vstdlib 的 `VEngineCvar007`（server.dll 直接导入 `g_pCVar` 与 `cvar`）。`FindVar` 拿到 ConVar 后直接写 `m_fValue`（`+0x2C`），不需要 `sv_cheats`，也不产生任何文件改动。

覆盖的 7 个服务端时长：

| ConVar | 作用 |
| --- | --- |
| `first_aid_kit_use_duration` | 医疗包治疗 |
| `defibrillator_use_duration` | 电击器 |
| `survivor_revive_duration` | 拉起倒地/挂边队友 |
| `ammo_pack_use_duration` | 弹药包 |
| `upgrade_pack_use_duration` | 燃烧/爆炸升级包 |
| `gas_can_use_duration` | 灌汽油 |
| `cola_bottles_use_duration` | 可乐 |

- 目标值 = 原始值 ÷ 倍率，下限 0.10s（3 tick，低于此值 use 事件可能被动画事件跳过）。
- 第一次成功找到 cvar 时缓存原始值；关闭开关、按 DEL 卸载都会写回原始值。
- 只在本机主机生效：远程服务器进程里没有 `server.dll`，模块显示 `NOT HOST` 并保持 0 写入。
- 药丸/肾上腺素没有 duration ConVar（动作是动画绑定的），不在本表内。

### B. 主机侧 netprop 直写（下一步）

要"立即完成当前动作"或覆盖没有 cvar 的交互（药丸、部分门/机关），需要 server 侧的 player 指针：

- hook `server.dll` 的 `CBasePlayer::PlayerRunCommand`，`this` 就是 server player；或经 `IServerGameEnts::EdictToBaseEntity` 从 edict 取。
- 每个命令把 `m_flProgressBarStartTime` 改成 `curtime - m_flProgressBarDuration + 0.05`，或把 `m_flProgressBarDuration` 改成 0.05。
- 只影响本地玩家，能立即结算当前进度条；代价是需要 server.dll 签名/偏移，随游戏更新维护。

### C. FastShoot（射速）

- 客户端 Q-Q / 切枪取消（`FastCycle`）只跳过动画与后摇，服务端仍按 `m_flNextPrimaryAttack` 放行，所以不是真射速。
- 真射速的三条路：
  1. `server.dll` hook `CBaseCombatWeapon::GetFireRate`（内部读武器脚本 `CycleTime`），返回值 ÷ 倍率；
  2. 本地主机改 `scripts/weapon_*.txt` 的 `CycleTime`（`sv_pure 0` 下生效，影响全服）；
  3. `host_timescale` 全局加速（僵尸、动画、冷却一起加速，属于另一种暴力）。
- 爆发射速（DoubleTap 式）可以完全客户端做：在武器就绪的帧，用 `CL_Move` 额外命令把批长扫过冷却，批内补射多发；现有 Speed 批处理已经具备管线，缺的是"就绪帧触发 + 每子命令保持 IN_ATTACK"的调度。

## 验收

1. 菜单 `Movement → HOST RULES` 显示 `Server: LOCAL HOST | Scaled: 7 cvars`，日志出现 `FastUse: scaled 7 host use-duration cvars by 5.00x`。
2. 记录治疗开始到 `m_iHealth` 实际变化的 tick 数：1× 与 5× 各 5 次，比较均值与离散度。
3. 关闭开关或按 DEL：cvar 回到原始值，日志出现 `FastUse: host use-duration cvars restored`。
4. 中途取消治疗：不回血、不多耗包；救人只结算一次；空仓/换弹/切枪期间不产生额外射击。

## 风险与边界

- 这是**服务端规则变更**，对本地主机全体幸存者（含 Bot）生效；联机服务器无效。
- 游戏更新若改名/移除 cvar，模块找不到就跳过并显示 0，不会写入未知地址。
- 0.10s 下限是经验值：更低可能让 use 动作的动画事件来不及触发，表现为"进度条瞬间消失但不结算"。