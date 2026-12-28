# AI 米卡仓库（ai-mika）

[English](README.md) | **简体中文**

**AI米卡开发板**（CN2710，兼容 PIC18F27Q10）相关的工程、游戏、实验与文档合集。每个工程都是独立、自包含的：进去看它的 `README.md`，按里边的步骤编译烧录即可。

## 板卡速览

| 项 | 说明 |
|---|---|
| 主控 | CN2710（与 Microchip PIC18F27Q10 软硬件 100% 兼容），内部 64 MHz 振荡器，Flash 128 KB |
| 显示 | 0.95 寸 128×64 OLED（SSD1315，I²C 0x3C），I²C 总线 RC3=SCL / RC4=SDA，复位 RC5 |
| 输入 | 5 向摇杆 NAV1（上 RA7 / 下 RA6 / 左 RC1 / 右 RC0 / 中心 OK = RB4）；RA1 键；旋转编码器 EN1 |
| 音频 | U3（CN34152A）功放推喇叭 SP2（PWM3 → RA3）；RC2 蜂鸣器 |
| 存储 | 24C128 EEPROM（I²C 0x50）、23LC1024 SRAM（SPI） |
| 传感器 | CN75 温度 0x49、SHT40 温湿度 0x44、QMI8658B IMU 0x6B、RPR-0521RS 光感 0x38、PAC1954 功率 0x20、MCP79410 RTC 0x6F/0x57 |
| 下载器 | MPLAB Snap（ICSP，接板子 J5 前 5 针，1→1）；**Snap 不给目标板供电**，板子必须单独插 Type-C |

⚠️ 硬件勘误：早期批次的 **X5 把 U3 的 VOUTB 短到地**，会导致 U3 发烫甚至拖垮电源（OLED 黑屏）。正确状态与排查见 [docs/hardware.md](docs/hardware.md) 的「U3 / X5 / C44 勘误」一节。

## 仓库结构

```text
ai-mika/
├── README.md                 英文主页（当前 GitHub 默认显示）
├── README.zh-CN.md           简体中文说明（本文件）
├── .gitignore
├── docs/
│   ├── hardware.md           板卡硬件速查：引脚、I²C 地址、电源、U3/X5/C44 勘误、ICSP 接线、黑屏排查
│   └── toolchain.md          环境准备、两种编译/烧录方式、常见报错对照
└── games/
    ├── ai-mika-snake/        贪吃蛇（诺基亚 3310 单色菜单风格）— 独立工程，看它的 README
    └── ai-mika-tilt-maze/    倾斜迷宫（IMU 倾斜滚球 + 光感开门，掌机街机风）— 独立工程
```

## 项目清单

| 路径 | 类型 | 内容 | 状态 |
|---|---|---|---|
| [`games/ai-mika-snake`](games/ai-mika-snake/README.md) | 游戏 | 贪吃蛇：主菜单/难度选择/最高分存档/暂停与结算菜单；U3 喇叭音效 + RB5 马达震动（吃果子/升级/撞车/新纪录）、双转向缓冲、撞车闪烁 | ✅ 可用 |
| [`games/ai-mika-tilt-maze`](games/ai-mika-tilt-maze/README.md) | 游戏 | 倾斜迷宫：QMI8658B 加速度计倾斜滚球 + RPR-0521RS 光感遮手开闸门；6 关 / 3 档难度 / 倒计时 / 最高分存档；马达与喇叭反馈 | ✅ 可用 |
| `labs/` | 外设实验 | 11 个 OLED + I²C 外设实验工程（温湿度、RTC、IMU、光感、功率、EEPROM、SRAM 等） | 规划中 |
| `tools/` | 工具 | 资源整理脚本、环境自检脚本等 | 规划中 |

> 新增工程时，在上表登记一行即可。

## 玩法速览

| | 贪吃蛇（`games/ai-mika-snake`） | 倾斜迷宫（`games/ai-mika-tilt-maze`） |
|---|---|---|
| 目标 | 吃果子变长，别撞墙也别咬到自己；吃满全屏 `YOU WIN!` | 倾斜滚球，吃完本关所有宝石后滚到小旗过关，共 6 关 |
| 主要操作 | 摇杆转向（支持连按两下，第二下在下一步生效） | 倾斜板子（QMI8658B 加速度计）；摇杆方向键也能推球（备用） |
| 其它按键 | OK / RA1 暂停；菜单里 OK = `Select`、RA1 = `Back` | OK = `SELECT`、RA1 = `Back`；暂停菜单里有 `RE-ZERO TILT` 重新取零位 |
| 特色 | U3 喇叭音效 + RB5 马达震动（吃 18 ms、升级 60 ms、撞车 190 ms、新纪录 3 下）、撞车闪烁、每档难度独立最高分 | 第 3 关起**手遮光感（OPT1，0x38）**开闸门；每关开局平放 650 ms 校准零位；每档难度独立最高分 |

每页底部都有软键提示（`Select`/`Back`、`[OK] SELECT`/`[RA1] BACK`），照着按就行。各页面、难度表、EEPROM 地址和可改参数见每个工程自己的 `README.md`。

## 快速开始

1. 装好环境：VS Code + **MPLAB Extension Pack**、**XC8 v4.00**、**PIC18F-Q_DFP**（步骤见 [docs/toolchain.md](docs/toolchain.md)）。
2. VS Code 打开要玩的游戏文件夹，例如 **`games/ai-mika-snake`** 或 **`games/ai-mika-tilt-maze`**（不是仓库根目录）。
3. 左侧 MPLAB 面板确认 `WXM_Demo` → `Tool: Snap`、`Toolchain: xc8@4.00`，执行「清理后再构建」。
4. 板子插 Type-C 上电、Snap 接 J5，`Ctrl+Shift+P` → `program` → **MPLAB: 编程设备**。
5. 烧完把 Type-C 和 Snap USB 都拔掉等两秒再上电，出现游戏主菜单（`SNAKE` 或 `TILT MAZE`）。

不想用 VS Code 也可纯命令行（工程根目录）：`cmake --preset default && cmake --build _build/WXM_Demo/default`。

## 新增一个工程怎么放

- 一个工程一个独立目录，放在对应分类下（`games/<name>/`、`labs/<name>/`、`tools/<name>/`），目录名用小写连字符。
- 工程目录自带：源码、`README.md`（用途 / 接线 / 按键 / 预期现象 / 改动点）、`.vscode/` 与 `cmake/` 构建配置、`.gitignore`。可以直接复制 `games/ai-mika-snake` 当模板再改。
- **不要提交** `_build/`、`out/`、`.vscode/*.mplab-local.json`（本机 Snap 序列号），根目录 `.gitignore` 已覆盖。
- **任何工程根目录都不要放额外的 `.hex`**：MPLAB 扩展会把根目录 hex 并进 hexmate 合并步骤，导致 `data conflicts` 链接失败。预编译固件请作为 GitHub Release 附件，或放在被忽略的 `out/` 里。
- 工程内部 CMake 名沿用原厂 `WXM_Demo` 没关系；目录名随便改。若要用 VS Code 的 MPLAB 扩展，注意**一次只打开一个工程文件夹**。

## 常用 Git 命令

```bash
git init
git add .
git commit -m "feat: add ai-mika repo with snake game"
git branch -M main
git remote add origin https://github.com/<你的用户名>/ai-mika.git
git push -u origin main
```

## 致谢与声明

- 驱动层（OLED / 按键 / I²C / PWM / EEPROM / 编码器）来自威芯米 AI米卡 官方 `WXM_Demo` 例程，版权归原作者；仓库内各工程只做了裁剪与扩展。
- 各游戏/实验的逻辑与界面为本仓库新增。仅供学习交流使用。
