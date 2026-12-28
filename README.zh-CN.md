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
    └── ai-mika-snake/        贪吃蛇（诺基亚 3310 单色菜单风格）— 独立工程，看它的 README
```

## 项目清单

| 路径 | 类型 | 内容 | 状态 |
|---|---|---|---|
| [`games/ai-mika-snake`](games/ai-mika-snake/README.md) | 游戏 | 贪吃蛇：主菜单/难度选择/最高分存档/暂停与结算菜单；U3 喇叭音效 | ✅ 可用 |
| `labs/` | 外设实验 | 11 个 OLED + I²C 外设实验工程（温湿度、RTC、IMU、光感、功率、EEPROM、SRAM 等） | 规划中 |
| `tools/` | 工具 | 资源整理脚本、环境自检脚本等 | 规划中 |

> 新增工程时，在上表登记一行即可。

## 快速开始（以贪吃蛇为例）

1. 装好环境：VS Code + **MPLAB Extension Pack**、**XC8 v4.00**、**PIC18F-Q_DFP**（步骤见 [docs/toolchain.md](docs/toolchain.md)）。
2. VS Code 打开 **`games/ai-mika-snake`** 这个文件夹（不是仓库根目录）。
3. 左侧 MPLAB 面板确认 `WXM_Demo` → `Tool: Snap`、`Toolchain: xc8@4.00`，执行「清理后再构建」。
4. 板子插 Type-C 上电、Snap 接 J5，`Ctrl+Shift+P` → `program` → **MPLAB: 编程设备**。
5. 烧完把 Type-C 和 Snap USB 都拔掉等两秒再上电，出现 `SNAKE` 主菜单。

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
