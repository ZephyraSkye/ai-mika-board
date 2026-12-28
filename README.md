# AI Mika Repo (ai-mika)

**English** | [简体中文](README.zh-CN.md)

A collection of projects, games, labs and docs for the **AI Mika development board** (CN2710, compatible with PIC18F27Q10). Every project is standalone and self-contained: open its folder, read its `README.md`, and follow the steps to build and flash.

> Detailed board and toolchain docs (`docs/`) and per-project READMEs are currently written in Chinese; the English homepage gives the overview and quick start.

## Board at a glance

| Item | Details |
|---|---|
| MCU | CN2710 (100% software/hardware compatible with Microchip PIC18F27Q10), internal 64 MHz oscillator, 128 KB Flash |
| Display | 0.95" 128×64 OLED (SSD1315, I²C 0x3C); I²C bus RC3=SCL / RC4=SDA, reset RC5 |
| Input | 5-way joystick NAV1 (UP RA7 / DOWN RA6 / LEFT RC1 / RIGHT RC0 / center OK = RB4); RA1 button; rotary encoder EN1 |
| Audio | U3 (CN34152A) amplifier driving speaker SP2 (PWM3 → RA3); RC2 buzzer |
| Storage | 24C128 EEPROM (I²C 0x50), 23LC1024 SRAM (SPI) |
| Sensors | CN75 temp 0x49, SHT40 temp/humidity 0x44, QMI8658B IMU 0x6B, RPR-0521RS light 0x38, PAC1954 power monitor 0x20, MCP79410 RTC 0x6F/0x57 |
| Programmer | MPLAB Snap (ICSP, first 5 pins of J5, 1→1). **Snap does not power the target** — power the board separately over USB Type-C |

⚠️ Hardware errata: on early boards **X5 shorts U3's VOUTB to GND**, making U3 overheat and possibly drag down the power rails (black OLED). See the "U3 / X5 / C44 errata" section in [docs/hardware.md](docs/hardware.md) for the correct configuration and troubleshooting.

## Repository layout

```text
ai-mika/
├── README.md                 English homepage (this file)
├── README.zh-CN.md           Chinese README
├── .gitignore
├── docs/                     (written in Chinese)
│   ├── hardware.md           pinout, I²C addresses, power rails, U3/X5/C44 errata, ICSP wiring, black-screen checklist
│   └── toolchain.md          environment setup, two build/flash workflows, common error reference
└── games/
    └── ai-mika-snake/        Snake (Nokia 3310 monochrome menu style) — standalone project, see its README
```

## Projects

| Path | Type | Description | Status |
|---|---|---|---|
| [`games/ai-mika-snake`](games/ai-mika-snake/README.md) | Game | Snake: main menu / difficulty select / high-score storage / pause & result menus; U3 speaker sound effects | ✅ Ready |
| `labs/` | Peripheral labs | 11 OLED + I²C peripheral projects (temp/humidity, RTC, IMU, light, power monitor, EEPROM, SRAM, …) | Planned |
| `tools/` | Tools | Asset download scripts, environment self-check, etc. | Planned |

> When adding a project, add a row to this table.

## Quick start (Snake)

1. Install the toolchain: VS Code + **MPLAB Extension Pack**, **XC8 v4.00**, **PIC18F-Q_DFP** (steps in [docs/toolchain.md](docs/toolchain.md)).
2. Open the **`games/ai-mika-snake`** folder in VS Code (not the repository root).
3. In the MPLAB panel confirm `WXM_Demo` → `Tool: Snap`, `Toolchain: xc8@4.00`, then run "Clean and Build".
4. Power the board over USB Type-C, wire Snap to J5, then `Ctrl+Shift+P` → `program` → **MPLAB: Program Device**.
5. After flashing, unplug both Type-C and the Snap USB, wait two seconds, then power up again — the `SNAKE` main menu appears.

Prefer the command line? From the project folder: `cmake --preset default && cmake --build _build/WXM_Demo/default`.

## Adding a new project

- One project per directory under its category: `games/<name>/`, `labs/<name>/`, `tools/<name>/` (lowercase, hyphenated).
- Each project ships its own sources, `README.md` (purpose / wiring / controls / expected behavior / tuning points), `.vscode/` and `cmake/` build config, and `.gitignore`. Easiest: copy `games/ai-mika-snake` as a template and adapt it.
- **Do not commit** `_build/`, `out/`, or `.vscode/*.mplab-local.json` (local Snap serial). The root `.gitignore` already covers them.
- **Never put extra `.hex` files in a project root**: the MPLAB extension merges root-level hex files through hexmate and fails with `data conflicts`. Attach prebuilt firmware to a GitHub Release, or keep it in the ignored `out/`.
- Keeping the original CMake project name `WXM_Demo` is fine; the directory name can be anything. With the MPLAB extension, open **one project folder at a time**.

## Handy Git commands (first publish)

```bash
git init
git add .
git commit -m "feat: add ai-mika repo with snake game"
git branch -M main
git remote add origin https://github.com/<your-name>/ai-mika.git
git push -u origin main
```

## Credits & disclaimer

- The driver layer (OLED / keys / I²C / PWM / EEPROM / encoder) comes from Wei Xin Semi's official AI Mika `WXM_Demo` example; copyright belongs to the original authors. Projects in this repo only trim and extend it.
- Game/lab logic and UI are new in this repository. For learning and exchange only.
