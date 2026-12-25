# Phoneway Open Source Tools

**Free native Windows tools for electronics, file extraction, classroom teaching, downloads, and mobile repair shops.**

Phoneway Open Source is a premium offline Windows x64 suite from Phoneway Technical Institute. Each tool is a portable `.exe` with a shared dark theme, Light toggle, and no administrator requirement. The apps run on **Windows 10 x64**, **Windows 11 x64**, and later Windows.

[Download the latest EXE release](https://github.com/Phoneway/phoneway-open-source/releases/latest) · [Source code](https://github.com/Phoneway/phoneway-open-source) · [MIT License](LICENSE)

![Windows](https://img.shields.io/badge/Windows-10%20%7C%2011%20x64-0078D4?logo=windows&logoColor=white)
![C++](https://img.shields.io/badge/C%2B%2B-20%20Win32-00599C?logo=cplusplus&logoColor=white)
![License](https://img.shields.io/badge/License-MIT-2ea44f)
![Release](https://img.shields.io/github/v/release/Phoneway/phoneway-open-source?label=Release)
![Downloads](https://img.shields.io/github/downloads/Phoneway/phoneway-open-source/total?label=Downloads)

## Download portable EXE files

No installer. Download a tool, open the `.exe`, and start working.

| Tool | Version | Portable EXE | Best for |
|---|---|---|---|
| Electronics Toolkit | 1.4.0 | `PhonewayElectronicsToolkit.exe` | Ohm's law, resistor codes, PCB, battery, and circuit calculators |
| File Unpacker | 1.7.0 | `PhonewayFileUnpacker.exe` | ZIP, 7Z, RAR, TAR, firmware images, and safe extraction |
| Digital Whiteboard | 1.5.0 | `PhonewayDigitalWhiteboard.exe` | Classroom teaching, pen drawing, PDF annotation, and export |
| Download Manager | 1.5.0 | `PhonewayDownloadManager.exe` | HTTP/HTTPS downloads, resume, checksums, and queues |
| Shop Management | 1.1.0 | `PhonewayShopManagement.exe` | Mobile repair shop customers, stock, sales, and repair jobs |

All five EXE files are published on the [GitHub Releases](https://github.com/Phoneway/phoneway-open-source/releases) page.

## Screenshots

### Electronics Toolkit
![Phoneway Electronics Toolkit dark theme](docs/screenshots/electronics-toolkit.png)

### File Unpacker
![Phoneway File Unpacker archive workstation](docs/screenshots/file-unpacker.png)

### Digital Whiteboard
![Phoneway Digital Whiteboard classroom](docs/screenshots/digital-whiteboard.png)

### Download Manager
![Phoneway Download Manager transfer library](docs/screenshots/download-manager.png)

### Shop Management
![Phoneway Shop Management repair desk](docs/screenshots/shop-management.png)

## Why this suite

- **100% native Windows apps** written in C++20 and Win32
- **Offline first**: no account, no cloud lock-in, no extra runtime installer
- **Windows 10 and Windows 11 x64**, with PerMonitorV2 DPI and long-path support
- **Portable EXE**: copy to a USB drive or workshop PC
- **Shared premium UI**: dark theme, Light mode, readable field hints
- **Open source**: inspect, build, and improve every tool

## Tool details

### Electronics Toolkit
Searchable engineering calculators for Ohm's law, resistor color codes, SMD markings, voltage dividers, LED resistors, capacitors, batteries, PCB traces, and more. Results update while typing. Copy, print, or export a PDF/text report.

Folder: [`Electronics Toolkit`](Electronics%20Toolkit)

### File Unpacker
Open archives and firmware images, preview files, verify checksums, and extract selected items. Supports common archive formats, Android sparse/super images, and supported OFP/OPS packages. Cancel, pause, hashing, and an output limit keep extraction under control.

Folder: [`File Unpacker`](File%20Unpacker)

### Digital Whiteboard
Classroom and editor workspaces with pen, eraser, shapes, text, images, ruler tools, PDF import, PNG/PDF export, undo/redo, and local recovery.

Folder: [`Digital Whiteboard`](Digital%20Whiteboard)

### Download Manager
Direct HTTP and HTTPS downloads with pause/resume, SHA-256 checks, scheduling, category folders, and a protected local queue. Completed files can be opened from the transfer list.

Folder: [`Download Manager`](Download%20Manager)

### Shop Management
A mobile repair shop desk for customers, inventory, sales, repair cases, labour, payments, search by name or mobile number, reports, and JSON backup.

Folder: [`Shop Management`](Shop%20Management)

## System requirements

- Windows 10 x64, Windows 11 x64, or later Windows
- No administrator rights
- No .NET, Java, or Visual C++ redistributable required for the portable EXE files

## Build from source

Each tool uses CMake and MSVC Release x64.

```powershell
powershell -File ".\Electronics Toolkit\build.ps1"
powershell -File ".\File Unpacker\build.ps1"
powershell -File ".\Digital Whiteboard\build.ps1"
powershell -File ".\Download Manager\build.ps1"
powershell -File ".\Shop Management\build.ps1"
```

Requirements: Windows x64, CMake 3.25+, Visual Studio with the C++ desktop workload, and the Windows SDK. File Unpacker downloads its pinned third-party libraries during `build.ps1`.

## SEO keywords

Windows electronics calculator, free Ohm's law calculator, resistor color code tool, Windows file unpacker, ZIP 7Z RAR extractor, digital whiteboard for classroom, Windows download manager, mobile repair shop management software, Phoneway open source tools, Windows 10 x64 portable EXE, Windows 11 x64 tools.

## License

This project is released under the [MIT License](LICENSE). Third-party libraries used by File Unpacker keep their own licenses and are fetched at build time.

## Disclaimer

The portable EXE files in GitHub Releases are unsigned development builds. Windows SmartScreen may ask for confirmation on first launch. Use File Unpacker only with archives and firmware you are authorized to open.
