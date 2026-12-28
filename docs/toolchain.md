# 环境搭建、编译与烧录

## 1. 软件清单

| 软件 | 版本 / 说明 |
|---|---|
| VS Code | 任意较新版本 |
| MPLAB Extension Pack | VS Code 扩展 `microchip.mplab-extension-pack`（含 MPLAB Core / Toolchains / CMake / AI 助手等） |
| MPLAB XC8 | **v4.00**（Free 版即可），默认装到 `C:\Program Files\Microchip\xc8\v4.00`（也可在 `D:\Microchip\xc8\v4.00`，工程会自动探测） |
| PIC18F-Q_DFP | **1.31.492**（或更新），用 MPLAB 的 Pack Manager 安装，默认在 `%USERPROFILE%\.mchp_packs` |
| CMake + Ninja | CMake ≥ 3.24；Ninja 在 PATH 中（装过 STM32CubeCLT 的话可借用其 `CMake\bin`、`Ninja\bin`） |
| MPLAB Snap | 调试/烧录器；首次使用扩展会下载调试后端，只需一次 |

## 2. 方式 A：VS Code + MPLAB 扩展（推荐）

1. 用 VS Code 打开**某一个工程目录**（例如 `games/ai-mika-snake`，不要开仓库根目录）。
2. 左侧出现 MPLAB 面板，能看到 `WXM_Demo`；展开 `Configuration: default` 确认：
   `Device: PIC18F27Q10`、`Toolchain: xc8@4.00`。`Tool` 默认是 Snap，若显示 `Simulator` 就点它改成你的 Snap（`Snap: <序列号>`）。
3. 构建：`Ctrl+Shift+P` → 输入 `Clean` → **MPLAB CMake: 建议清理后再构建**。产物在 `out\WXM_Demo\default.hex`。
4. 烧录：板子先插 Type-C 上电，Snap 接 J5 前 5 针（1→1）；`Ctrl+Shift+P` → `program` → **MPLAB: 编程设备** → 选 `default (WXM_Demo)`。
5. 输出看到下面三行才算真的烧进去了：
   ```text
   Target device PIC18F27Q10 found.
   Device Id = 0x7100
   Programming complete [x.xxx s]
   ```
6. 烧完把 Type-C 和 Snap USB 都拔掉，等两秒再插回上电（干净 POR）。

## 3. 方式 B：命令行（CMake / ipecmd）

**编译**（在工程根目录）：

```bash
cmake --preset default
cmake --build _build/WXM_Demo/default
```

**烧录**（MPLAB X IDE 安装目录自带 ipecmd，仅用到这一个组件）：

```powershell
ipecmd.exe -P18F27Q10 -TPSNAP -F"out\WXM_Demo\default.hex" -M -OL
```

- `-M`：擦除 + 烧写 + 校验；`-OL`：烧完释放复位立即运行。
- 只读验证接线：`ipecmd.exe -P18F27Q10 -TPSNAP -I`（出现 `Device Id = 0x7100` 即通）。
- 输出里出现 `DFP Version Used : PIC18F-Q_DFP,1.31.492,Microchip` 是正常信息，表示加载了哪版器件包。

## 4. 路径覆盖（换机器时）

| 项 | 默认 | 覆盖方式 |
|---|---|---|
| XC8 目录 | 自动探测 `%ProgramFiles%\Microchip\xc8\v4.00`、`C:/Program Files/...`、`D:/Microchip/...` | `-DXC8_DIR=<目录>` 或环境变量 `XC8_DIR` |
| DFP 仓库 | `%USERPROFILE%\.mchp_packs`（Linux/macOS `$HOME/.mchp_packs`） | `-DPACK_REPO_PATH=<目录>` 或环境变量 `MCHP_PACKS` |
| DFP 版本 | 自动取 `PIC18F-Q_DFP` 下已装版本 | `-DPIC18F_DFP=<包目录>` |

## 5. 常见报错对照

| 报错 / 现象 | 原因 | 处理 |
|---|---|---|
| `Requested compiler "xc8@2.40" not available` | 工程（原厂 2.40）与你装的 4.00 版本不一致 | 本仓库工程已改成 `xc8@4.00`；旧工程改 `.vscode/*.mplab.json` 的 `provider` |
| 输出 `M030-SIM`、烧录只花 0.006 秒 | Tool 是 **Simulator**，烧进模拟器了 | MPLAB 面板把 `Tool: Simulator` 改成 `Snap` |
| `Target Device ID (0x0) is an Invalid Device ID` | 芯片完全不应答：板子没上电 / ICSP 没接 / 复位被拉低 | 先量 3V3 = 3.3V；查 J5 排线 1 脚方向；先给板子上电再插 Snap；`Ctrl+Alt+M` 无效时用命令面板 `program` |
| LVP / MCLRE 相关提示 | Snap 只支持低压编程 | 保证工程 `LVP = ON`；若芯片已被写成 LVP=OFF 需高压编程器全片擦除 |
| `hexmate ... data conflicts` | 工程根目录里放了额外的 `.hex` | 删除根目录多余 hex（预编译固件放 `out/` 或 Release 附件） |
| `-mdfp` 相关错误 / `Unable to locate DFP` | 器件包路径不对（需指到 `.../<DFP>/xc8` 子目录）或路径含中文 | 用本仓库自动探测，或指定 `PIC18F_DFP`；工程路径尽量不含中文 |
| 烧录成功但程序不跑 / 屏幕不亮 | Snap 还插着只拔插 Type-C，没产生干净 POR；或 3V3 被拖垮 | Type-C 与 Snap USB 都拔掉再上电；查 U3 是否发烫、3V3/12V |
| 首次烧录/后端下载很慢 | MPLAB 扩展首次下载 `mplab_backend`（约 227 MB） | 等一次即可；之后本地缓存 |

## 6. 烧录后自检（贪吃蛇）

- 上电响一声短音（1200 Hz）；
- 显示 `SNAKE` 主菜单（标题 + 分隔线 + 4 项列表 + 底部 `Select`）；
- RA4 LED 每秒闪一次（MCU 心跳）；
- 摇杆上/下移动选中条，OK 进入 `New Game` → `READY 3-2-1` → 开跑。
