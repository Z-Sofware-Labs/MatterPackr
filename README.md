# MatterPackr — Native Qt 6 Desktop Archive Manager

**MatterPackr** is a fast, lightweight, cross-platform archive manager built with **100% native Qt 6 (C++20)**, `libarchive`, and the pinned **7-Zip SDK**.

It does **not** use Electron, Tauri, WebViews, or browser runtimes. It compiles to a slim native binary (**~2.2 MB** executable on Windows, **~13 MB** installer with bundled Qt 6 runtime) designed to stay fast and responsive even on low-RAM systems and older CPUs.

<p align="center">
  <img src="src/assets/screenshot.png" alt="MatterPackr Desktop UI" width="760" />
  <br />
  <em>MatterPackr — Native Qt 6 Desktop Interface (Dark Mode)</em>
</p>

---

## Supported Archive Formats

MatterPackr focuses on the 11 most common archive and disk-image formats:

| Format | Extensions | Read / Inspect / Extract / Test | Create / Add / Delete | Password / Encryption |
| :--- | :--- | :---: | :---: | :---: |
| **ZIP** | `.zip`, `.zipx` | Yes | Yes | AES-256 (creation & decryption) |
| **7-Zip** | `.7z` | Yes | Yes | AES-256 + encrypted headers (via 7-Zip SDK) |
| **TAR** | `.tar` | Yes | Yes | — |
| **TAR + GZIP** | `.tar.gz`, `.tgz` | Yes | Create | — |
| **GZIP** | `.gz` | Yes | — | — |
| **RAR** | `.rar` | Yes | Read-only | Password-protected read |
| **ISO** | `.iso` | Yes | Read-only | — |
| **CAB** | `.cab` | Yes | Read-only | — |
| **IMG** | `.img` | Yes | Read-only | — |
| **CPIO** | `.cpio` | Yes | Read-only | — |
| **AR / DEB** | `.ar`, `.a` | Yes | Read-only | — |

> **Note**: Developer-only BZip2 and XZ formats (`.bz2`, `.tar.bz2`, `.tbz2`, `.xz`, `.tar.xz`, `.txz`) are intentionally excluded and cleanly reported as unsupported.

---

## Key Features

### Browsing & Navigation
- **Dual View Modes**: Switch instantly between **Classic** (WinZip-style flat list of all entries) and **Explorer** (WinRAR / 7-Zip-style hierarchical folder browsing with `[..]` parent navigation and aggregated folder sizes).
- **Two-Pane Folder Tree**: Collapsible folder tree sidebar synced with the active archive directory.
- **Debounced Live Search / Filter**: Filter large archives in real time by filename, path, type, or CRC-32 (`Ctrl+F` / `Esc`) without stalling on every keystroke.
- **Virtualized Table Grid**: `QTableView` with fixed O(1) row sizing, movable/resizable persisted columns, rubber-band marquee selection, `Ctrl`/`Shift` multi-select, and optional row selection checkboxes.

### Archive Operations & Safety
- **Non-Blocking Background Workers**: Opening, creating, adding, extracting, testing, and deleting run off the UI thread with cooperative cancellation and progress feedback.
- **Drag-and-Drop**: Drag files from your desktop into MatterPackr to add them to an archive, or drag entries out of MatterPackr directly into Explorer/Finder/file managers.
- **CheckOut Staging**: Temporarily extract an archive into a staging folder (with optional shortcuts) and automatically prompt to clean up when finished.
- **In-Place File Viewing**: Double-click any file inside an archive to extract and open it transparently in your default OS app (automatically cleaned up on exit).
- **Real Integrity Testing**: Validates entry metadata, path safety, and full payload decompression into an auto-cleaned temporary workspace.
- **Atomic Archive Replacement**: Modifying `.zip`, `.7z`, or `.tar` stages the rebuilt archive in the same directory and atomically swaps it (`ReplaceFileW` on Windows) so the original stays intact if anything fails or is cancelled.
- **Zip-Slip & Path Traversal Protection**: Safely strips leading `/` and `\` and skips root `.` entries (for ISO/TAR/CPIO compatibility) while strictly blocking `..` traversal, drive-letter paths, and UNC paths.
- **Full Unicode / International Path Support**: Uses Windows wide-character (`_w`) `libarchive` APIs and UTF-8 headers (`hdrcharset=UTF-8`) so archives with Japanese, Chinese, Korean, Cyrillic, or accented characters in archive paths or inner filenames open, create, and extract cleanly.

### Desktop Integration & Appearance
- **Themes**: **Device** (auto-follows Windows/OS light & dark mode, including Win32 DWM dark title bars), **Light**, and **Dark** themes.
- **OS File Associations & Custom Icons**: Built-in **Options → File Formats** manager with custom filetype icons across Windows (`.ico` + Registry Capabilities), macOS (`.icns` + `Info.plist`), and Linux (FreeDesktop `.desktop` + hicolor MIME icons).
- **Favorites**: Bookmark frequently accessed archives for one-click access.
- **Built-in Update Checker**: Checks GitHub Releases via `UpdateManager`.

---

## Architecture & Performance

- **Framework**: Qt 6.2+ (`Core`, `Gui`, `Widgets`, `Network`, `Svg`) — no `Qt6::Concurrent`, no WebEngine/Chromium.
- **Language & Build**: C++20, CMake 3.20+, Ninja/MSVC/MinGW/Clang/GCC with section-level dead-code stripping (`-ffunction-sections -fdata-sections -Wl,--gc-sections,-s` / `/Gy /OPT:REF /OPT:ICF`).
- **Archive Engine**: Pinned `libarchive` v3.7.7 + static `zlib` v1.3.1 + pinned **7-Zip SDK** (for encrypted `.7z` creation), fetched automatically via CMake `FetchContent` (or `MATTERPACKR_USE_SYSTEM_LIBARCHIVE=ON` for system packages).
- **Low-RAM Optimizations**: Compact `ArchiveItem` layout (`quint32` IDs, `qint64` timestamps, no redundant per-row display caches), 64×64 embedded UI icons (~53 KB total), hoisted 256 KB streaming write buffers, and O(N × depth) selective extraction matching.

---

## Directory Layout

```text
├── native-qt/                  # Native Qt 6 C++20 Desktop Application
│   ├── CMakeLists.txt          # CMake build + FetchContent (zlib, libarchive, 7-Zip SDK)
│   ├── Info.plist.in           # macOS app bundle & document type associations
│   ├── MatterPackr.rc          # Windows executable version & icon resource
│   ├── resources.qrc           # Embedded Qt stylesheets, SVGs, and compact 64x64 UI icons
│   ├── resources/              # App themes, toolbar SVGs, filetype icons, macOS .icns
│   ├── src/                    # C++20 source (MainWindow, ArchiveBackend, SevenZipBackend, ArchiveModel, dialogs)
│   └── tests/                  # CTest smoke test suite (7Z, ZIP, encrypted, Unicode)
├── packaging/                  # Windows NSIS installer, Linux .deb/.rpm/tar.gz, icon generators
├── .github/workflows/          # Cross-platform CI/CD release builds (Windows, macOS, Linux)
├── build-dev.ps1               # Windows one-command dev build & deploy script
└── licenses/                   # Third-party license notices
```

---

## Building from Source

### Windows (PowerShell + Qt 6 MinGW or MSVC)
Using the included dev script:
```powershell
.\build-dev.ps1 -Run
```
Or manually with CMake + Ninja:
```powershell
cmake -S native-qt -B native-qt/build -G "Ninja" -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="C:\Qt\6.6.2\msvc2019_64"
cmake --build native-qt/build --config Release
.\native-qt\build\MatterPackr.exe
```

### Linux (Ubuntu / Debian / Fedora / Arch)
```bash
# Ubuntu / Debian dependencies
sudo apt update && sudo apt install -y build-essential cmake ninja-build qt6-base-dev libqt6svg6-dev libgl1-mesa-dev

cmake -S native-qt -B native-qt/build -G "Ninja" -DCMAKE_BUILD_TYPE=Release
cmake --build native-qt/build --parallel
./native-qt/build/MatterPackr
```

### macOS (Apple Silicon & Intel)
```bash
brew install qt@6 cmake ninja
cmake -S native-qt -B native-qt/build -G "Ninja" -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$(brew --prefix qt@6)"
cmake --build native-qt/build --parallel
open native-qt/build/MatterPackr.app
```

### Running the Smoke Tests
```bash
ctest --test-dir native-qt/build --output-on-failure
```

---

## License

Copyright © 2026 Z Software Labs. See [LICENSE](LICENSE) for details.
