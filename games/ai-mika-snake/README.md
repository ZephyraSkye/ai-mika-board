# ai-mika-snake · AI米卡贪吃蛇（诺基亚 3310 风格）

> 仓库路径：`games/ai-mika-snake/`。板卡引脚/勘误见 [docs/hardware.md](../../docs/hardware.md)，环境与烧录报错见 [docs/toolchain.md](../../docs/toolchain.md)。

给 **AI米卡开发板**（CN2710，兼容 PIC18F27Q10）做的小游戏：经典贪吃蛇。128×64 单色 OLED 上按 **诺基亚 3310 手机菜单**的风格做的界面——标题栏 + 分隔线、整行反白选中的列表、底部左右软键（`Select` / `Back`）；游戏区是一圈 1px 边框 + 纯色方块蛇 + 一个小点食物。

- 目标芯片：PIC18F27Q10（CN2710 100% 兼容）
- 编译器：XC8 v4.00，器件包 PIC18F-Q_DFP（1.31.492 验证通过）
- 烧录器：MPLAB Snap（ICSP，接板子 J5）
- 体积：Flash 约 16.8 KB / 12.8%，RAM 约 1.3 KB / 39%

---

## 一、准备环境

| 项 | 要求 |
|---|---|
| VS Code | 安装扩展 **MPLAB Extension Pack**（`microchip.mplab-extension-pack`，含 MPLAB Core / Toolchains / CMake / clangd） |
| C 编译器 | **MPLAB XC8 v4.00**（Free 版即可） |
| 器件包 | **PIC18F-Q_DFP**，通过 MPLAB Pack Manager 安装（默认在 `%USERPROFILE%\.mchp_packs`） |
| 构建工具 | CMake ≥ 3.24、Ninja（MPLAB 扩展会用到） |
| 硬件 | AI米卡开发板、MPLAB Snap、Type-C 数据线（板子需单独用 Type-C 供电，Snap 不给目标板供电） |

> 编译器与器件包路径**不需要手动改**：工程的 `toolchain.cmake` / `rule.cmake` 会自动探测 XC8 和 DFP；探测不到时可显式指定（见第四节）。

## 二、方式 A：VS Code 导入编译（推荐）

1. 把本目录用 VS Code **文件 → 打开文件夹** 打开（信任工作区）。
2. 等左侧出现 **MPLAB** 图标和面板，展开能看到 `WXM_Demo`（工程内部沿用原厂工程名，目录是 `cmake/WXM_Demo/default`，属正常）。
3. 面板里 `Configuration: default` 确认：`Device: PIC18F27Q10`、`Toolchain: xc8@4.00`；`Tool` 默认是 Snap，点它可改成你自己的 Snap 序列号。
4. 构建：`Ctrl+Shift+P` → 输入 `Clean` → **MPLAB CMake: 建议清理后再构建**（或面板里的构建按钮）。
5. 产物：`out\WXM_Demo\default.hex`（和 `default.elf`）。

**烧录**：板子插 Type-C 上电，Snap 的 ICSP 排线接板子 J5（前 5 针，1→1）；`Ctrl+Shift+P` → `program` → **MPLAB: 编程设备** → 选 `default (WXM_Demo)`。输出出现：

```text
Target device PIC18F27Q10 found.
Device Id = 0x7100
Programming complete
```

才算成功。烧完后 **Type-C 和 Snap USB 都拔掉等两秒再插回上电**（干净的上电复位），出现 `SNAKE` 主菜单。

## 三、方式 B：命令行编译

在仓库根目录：

```bash
cmake --preset default
cmake --build _build/WXM_Demo/default
```

产物同样是 `out/WXM_Demo/default.hex`。（等价于在 `cmake/WXM_Demo/default` 目录里用 MPLAB 的预设 `cmake --preset WXM_Demo_default_conf` 再 `cmake --build`。）

需要 PATH 里能找到 `cmake` 和 `ninja`（例如装过 STM32CubeCLT 的话自带的也能用）。

## 四、路径自定义（换机器时）

| 想覆盖什么 | 默认行为 | 指定方式 |
|---|---|---|
| XC8 v4.00 安装目录 | 依次探测 `%ProgramFiles%\Microchip\xc8\v4.00`、`C:/Program Files/Microchip/xc8/v4.00`、`D:/Microchip/xc8/v4.00` | `cmake --preset default -DXC8_DIR=<目录>` 或环境变量 `XC8_DIR` |
| DFP 包仓库根目录 | `%USERPROFILE%\.mchp_packs`（Linux/macOS 为 `$HOME/.mchp_packs`） | `-DPACK_REPO_PATH=<目录>` 或环境变量 `MCHP_PACKS` |
| 用哪个 DFP 版本 | 自动取 `PIC18F-Q_DFP` 下已安装的目录 | `-DPIC18F_DFP=<包目录，如 .../PIC18F-Q_DFP/1.31.492>` |

常见报错：

- `XC8 v4.00 not found` → 没装 XC8 或路径不在默认位置，按上表指定 `XC8_DIR`。
- `PIC18F-Q_DFP not found ...` → 在 MPLAB 的 Pack Manager 里装 `PIC18F-Q_DFP`，或指定 `PACK_REPO_PATH` / `PIC18F_DFP`。
- `Target Device ID (0x0) is an Invalid Device ID` → 目标板没供电或 ICSP 没接好（先给板子插 Type-C、量 3V3=3.3V、检查排线 1 脚方向），和工程无关。
- `hexmate ... data conflicts` → 工程根目录里多了额外的 `.hex` 文件，删掉即可（MPLAB 扩展会把根目录 hex 并进合并步骤）。

---

## 五、玩法与界面

所有菜单页共用同一套诺基亚式骨架：

```text
┌────────────────────────────┐
│ SNAKE                      │  标题行（page 0）
│────────────────────────────│  1px 分隔线（y=10）
│ New Game                   │
│▓▓ Level      ▓▓▓▓▓▓▓▓▓▓▓▓▓▓│  选中行 = 整行反白（白条黑字）
│ High Score                 │
│ Help                       │
│                            │
│────────────────────────────│  1px 分隔线（y=55）
│ Select                     │  底部软键：左 Select(摇杆 OK)、右 Back(RA1)
└────────────────────────────┘
```

| 页面 | 标题 | 内容 | 左软键（摇杆中心 OK） | 右软键（RA1） |
|---|---|---|---|---|
| 主菜单 | `SNAKE` | `New Game` / `Level` / `High Score` / `Help` | Select | — |
| 难度 | `LEVEL` | `EASY` / `NORMAL` / `HARD` | Select：选定并开局 | Back |
| 最高分 | `HIGH SCORE` | `EASY 0120` / `NORMAL 0080` / `HARD 0040` | Back | Back |
| 帮助 | `HELP` | 4 行操作说明 | Back | Back |
| 暂停 | `PAUSED` | `Continue` / `Restart` / `Main Menu` | Select | Back = 继续游戏 |
| 结算 | `GAME OVER` / `YOU WIN!` | `SCORE xxxx`、`NEW RECORD!` 或 `HIGH xxxx` | New Game（同难度重开） | Menu（回主菜单） |

**开局页**：标题 `READY`，中间 `LEVEL: NORMAL` + 3 倍大号 `3 → 2 → 1`（每 0.7 秒跳一格，OK/RA1 可跳过），底部软键 `Skip`。

**游戏中**：

```text
┌────────────────────────────┐
│SCORE 0010    L2    HI 0120 │  状态栏：本局分 | 等级 | 最高分
│  ┌────────────────────────┐│
│  │                        ││  1px 边框（x=6..121, y=9..60）
│  │   ███████████          ││  纯色方块蛇（16×7 格，每格 7px）
│  │          ●             ││  食物 = 格中心 3×3 小点
│  │                        ││
│  └────────────────────────┘│
└────────────────────────────┘
```

升级时场地中间弹出反白条 `LEVEL n`，停留 **0.5 秒**。

**撞车反馈**：撞墙或咬到自己时，蛇头那一格先反白闪两下（约 0.24 s），再切到 `GAME OVER` 结算页；结算页出现后同时响结束音 + 马达长震。

**转向缓冲（两格）**：一次走步之前可以按两下方向——第一下是这一步要转的方向，第二下会被记住、在下一步生效（比如高速时「上、左」连着按不会丢掉「左」）。每次转向都和**它前一个方向**比较合法性，所以不会 180° 掉头。

### 按键对应

| 按键 | 菜单里 | 游戏中 |
|---|---|---|
| 摇杆 上/下 | 列表上下移动（循环） | 转向（可连续按两下，见上） |
| 摇杆 左/右 | 不用 | 转向（反向被忽略） |
| 摇杆中心 OK（RB4） | 左软键 Select | 暂停（进暂停菜单） |
| RA1（KEY_NEXT） | 右软键 Back（返回/继续） | 暂停（进暂停菜单） |

### 难度与进阶

每吃 **5 个果子升 1 级**（最高 L9）：

| 难度 | 初始步长 | 每升一级 | 最快下限 | 吃到第 5 个（L2） |
|---|---|---|---|---|
| EASY | 260 ms | −20 ms | 130 ms | 240 ms |
| NORMAL（默认） | 200 ms | −18 ms | 90 ms | 182 ms |
| HARD | 150 ms | −15 ms | 60 ms | 135 ms |

吃一个 +10 分；撞墙或咬到自己结束（尾巴当步让开的那格不算）；16×7 格吃满显示 `YOU WIN!`。

### 最高分存档（EEPROM 24C128，每难度独立）

基址 `0x0100`，每档 4 字节，前 3 字节为 `lo, hi, 0xA5^lo^hi` 校验：

| 难度 | 地址 |
|---|---|
| EASY | `0x0100` |
| NORMAL | `0x0104` |
| HARD | `0x0108` |

### 声音（U3 功放推喇叭 SP2）

PWM3 → RA3 → R16 1k → U3 VINA/VINB → **VOUTA（7 脚）→ C43 10µF → SP2**；VOUTB（5 脚）悬空（原厂勘误处理后的状态，X5、C44 不装）。占空比 `TONE_DUTY_PCT = 5`，每次响完立刻 `PWM3_Self_Stop()` 把 RA3 拉低。

| 事件 | 音调 | 时长 |
|---|---|---|
| 列表移动 / 确认（按键音风格） | 1200 Hz | 8–20 ms |
| 吃果子 | 2000 Hz | 25 ms |
| 升级 | 1200 → 2000 Hz | 25 + 40 ms |
| 倒计时 3-2-1 / GO | 2000 Hz | 20 / 45 ms |
| 游戏结束（撞墙 / 咬到自己） | 800 → 500 Hz | 70 + 120 ms |
| 游戏结束 · 新纪录 | 2000 → 1200 Hz（更亮的两声） | 45 + 70 ms |

### 震动反馈（RB5 振动马达 M1）

马达是 `RB5 → R49 → Q4` 的 GPIO 闸门（`Motor_On()/Motor_Off()`，来自 `pwm_self.c`），高电平就转。
脉冲**由主循环计时**（`motor_pulse()` / `motor_pattern()` + `motor_poll()`），不用 `delay_ms()` 死等，所以震动不会卡住蛇的移动；进入菜单 / 开局时会 `motor_stop()` 清掉残余脉冲。

| 事件 | 震动 |
|---|---|
| 菜单上下移动、确认、暂停、继续（每一次按键音） | 短促一下（8–24 ms，诺基亚按键手感） |
| 吃果子 | 18 ms |
| 升级（第 5、10… 个果子） | 60 ms（比吃果子更实的一下） |
| 倒计时 3-2-1 / GO、跳过倒计时 | 12 ms / 25 ms |
| 游戏结束（撞墙或咬到自己） | 190 ms 长震，和结束音同步结束 |
| 游戏结束 · 新纪录 | 撞墙长震后，再补两下 45 ms 的庆祝脉冲（间隔 50 ms） |

> 板子上的 U3 若曾因 X5 短地损伤：长时间游戏后摸一下 U3，明显发烫就把 `TONE_DUTY_PCT` 降到 `3u`，或把 `beep()` 改成空函数静音。
> 不想震动就把 `main.c` 里的 `motor_pulse()` 和 `motor_pattern()` 函数体改成空（`motor_poll` 里 `motor_on` / `motor_pulses` 恒为 0 自然不再动作）；RC2 蜂鸣器不用。

---

## 六、目录结构

```text
ai-mika-snake/
├── README.md
├── .gitignore
├── main.c                    游戏逻辑 + 诺基亚风格页面 + 绘制
├── oled.c / oled.h           原厂 OLED 驱动 + DrawPixel/FillRect/DrawRect/InvertRect
├── keys_self.c / .h          原厂 6 键消抖 + 事件队列
├── i2c_hw.c / .h             MSSP2 硬件 I2C（RC3=SCL, RC4=SDA）
├── encoder_self.c / .h       原厂编码器（中断里调用其扫描函数）
├── pwm_self.c / .h           PWM3 推 U3 喇叭 + Motor_Init()
├── eeprom_24c128.c / .h      原厂 EEPROM 驱动（三档最高分）
├── delay.h                   _XTAL_FREQ 64MHz
├── CMakeLists.txt            根包装，供 `cmake --preset default`
├── CMakePresets.json
├── .vscode/
│   ├── WXM_Demo.mplab.json   MPLAB 工程定义（Device / Snap / xc8@4.00）
│   └── settings.json         cmake.sourceDirectory 等（已改相对路径）
└── cmake/WXM_Demo/default/   MPLAB 扩展工程（原厂结构）
    ├── CMakeLists.txt
    ├── CMakePresets.json
    └── .generated/           rule / file / main / toolchain / overrides（已做可移植处理）
```

- 工程内部名沿用原厂 `WXM_Demo`（`cmake/WXM_Demo/default`、产物 `out/WXM_Demo/default.hex`），只是仓库目录叫 `ai-mika-snake`，不用改任何配置。
- `out/`、`_build/` 已在 `.gitignore` 中；别人 clone 后编译生成。
- `.vscode/WXM_Demo.mplab-local.json`（本机 Snap 序列号）不进仓库，扩展会自动生成。

## 七、想改的话

| 想改什么 | 在 `main.c` 里找 |
|---|---|
| 场地大小 / 格子像素 | `COLS`、`ROWS`、`CELL`、`GX`、`GY` |
| 三档难度参数 | `diff_start` / `diff_drop` / `diff_floor` |
| 菜单条目 | `main_items` / `pause_items` / `help_lines` |
| 几颗果子升一级 | `snake_step()` 里 `eaten / 5u + 1u` |
| 升级横幅时长（0.5 s） | `snake_step()` 里 `ms_to_ticks(500u)` |
| 最高分档位地址 | `HI_BASE`（默认 `0x0100`，每档 +4） |
| 软键文字 | 各 `draw_*()` 末尾的 `draw_softkeys("Select", "Back")` |
| 音量 / 音调 | `TONE_DUTY_PCT`、`beep()` 的 `hz` |
| 震动时长 | 吃果子 `18` / 升级 `60` / 撞车 `190`（`motor_pulse(...)` 的调用处）、新纪录 `motor_pattern(3, 45, 50)`、菜单 `click()` |
| 转向缓冲深度 | `queued_dir` / `queued_valid`（`PG_PLAY` 的方向处理里；只能缓冲 1 个，想要 3 层再加一个变量即可） |
| 撞车闪烁次数 | `death_flash()` 里的 `i < 2u` 和 `delay_ms(...)` |

## 八、来源与致谢

- 驱动层（`oled.c`、`keys_self.c`、`i2c_hw.c`、`encoder_self.c`、`pwm_self.c`、`eeprom_24c128.c`）来自威芯米 AI米卡 官方 `WXM_Demo` 例程，版权归原作者；`oled.c/.h` 仅新增了 4 个帧缓冲绘图函数（`OLED_DrawPixel` / `FillRect` / `DrawRect` / `InvertRect`）。
- 游戏逻辑、难度/存档、诺基亚风格菜单与页面为在本例程基础上新增。
- 仅供学习交流使用；原厂驱动与资料版权归威芯米（Wei Xin Semi）及原作者所有。
