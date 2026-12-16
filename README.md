# MedAI — Local Multi-Specialist AI Hub & Custom Room Builder (C++20 · Pure SDL3 · `libinfer`)

**MedAI** (`v1.1.0` — Final Edition) is a fast, 100% offline, cross-platform C++20 desktop AI assistant built with **pure SDL3 + SDL3_ttf**, **OS system fonts only** (zero bundled `.ttf` assets, zero Dear ImGui), and **in-memory GGUF inference** powered by [`codeboxqc/libinfer`](https://github.com/codeboxqc/libinfer) (with optional `llama.cpp` C-API fallback and zero CLI inference subprocesses).

---

## Key Highlights

- **4 Independent AI Specialist Rooms** — Dedicated startup hub with 4 isolated workspaces, custom vector animations, tailored system prompts, quick-prompt chips, and separate persistent history files:
  1. **Medical Doctor** (`biomistral-ggml-model-Q4_K_M.gguf`) — Animated Doctor avatar, medical pathophysiology/terminology Q&A, educational safety boundaries (`history_medical.json`).
  2. **Mathematics AI** (`Mathematics-DeepSeek-R1-0528-Qwen3-8B-Q4_K_M.gguf`) — Animated geometric rings, axes & sine wave, step-by-step proofs & derivations (`history_math.json`).
  3. **Physics AI** (`Physics-AI-Qwen3.5-9B-Q4_K_M.gguf`) — Animated 3D-tilted atomic orbitals & electrons, physical laws, units & derivations (`history_physics.json`).
  4. **MegaScience AI** (`Qwen3-8B-MegaScience.i1-Q4_K_M.gguf`) — Animated rotating DNA double-helix, cross-disciplinary biology, chemistry & genetics (`history_megascience.json`).
- **Auto-Discovery & One-Click Cancellable GGUF Download** — Scans `<exe>/models/*.gguf` (plus parent/working-directory `models/` folders) automatically. If a room's GGUF model isn't on disk yet, clicking its card downloads it atomically (`.part` → validated `.gguf`) with live byte progress and instant cancellation.
- **Full-Screen Animated Loading Screen** — Concentric neural rings, orbiting particles, live progress bar, and non-blocking **Cancel** that never freezes the UI thread.
- **High-Performance & Low-Memory Architecture**:
  - **KV-Cache Prefix Reuse**: Multi-turn follow-up questions reuse resident KV cache tokens (`infer_generate_chat_turn_v2`) instead of re-evaluating the entire chat history.
  - **Zero-Copy `mmap` + Flash Attention + N-Gram Prompt Lookup**: Auto-tuned via `libinfer`'s `INFER_PROFILE_MAX_SPEED` with automatic GPU → CPU fallback.
  - **Instant 0 ms Room Re-Entry**: Returning to a room whose GGUF model is already resident in RAM opens immediately without reloading weights.
  - **Zero-Allocation Frame Rendering**: Reusable `thread_local` geometry scratch buffers, LRU text texture cache, and dirty-flagged per-message line-wrap caching keep idle/scrolling CPU usage minimal.
- **Rich Pure-SDL3 Desktop UX**:
  - Character-level click-and-drag text selection, **Right-Click Copy/Paste**, `Ctrl/Cmd+C` / `Ctrl/Cmd+V`, per-message **Copy**, per-paragraph **P** copy, and **Regenerate**.
  - **`Think: OFF / ON` Toggle**: Suppresses `<think>...</think>` reasoning blocks behind the live Thinking animation by default, or streams them live when toggled `ON`.
  - **`File` Direct Document Analysis**: Native OS file picker (`SDL_ShowOpenFileDialog`) sends `.txt`, `.md`, `.csv`, `.log`, `.json`, `.cpp`, `.h`, `.py` files straight to the active AI specialist.
  - **`Exp` Markdown Export**: Exports the current room's Q&A session to `config/export_<domain>.md`.
  - **`Cfg` Live Settings Dialog**: In-app tuning for Temperature, Max Tokens, Context Size, and CPU Threads (with live thread updates and built-in tuning guide).
  - **5 Built-In Themes + 6 Accent Swatches**: *Graphite*, *Medical Blue*, *Medical Green*, *Violet AI*, and *Clinical Light*.
  - **Custom AI Room Builder (`+ New AI Room` / Hub Builder Card)**: Create, edit, and delete unlimited custom AI Specialist rooms right inside the app (pick any local `.gguf` or paste a HuggingFace `.gguf` download URL, custom title, badge, system prompt, accent swatch, and 6 animated avatar styles including `Code` and `Neural`), saved to `config/custom_domains.json`.
  - **Formatted Markdown, Code Blocks & Unicode Math/Chemistry**: Renders `# Headings`, bullets, shaded `Mono` code/formula blocks with 1-click **`Copy <>`** buttons, and converts LaTeX/chemical formulas (`\text{H}_2\text{S}` → `H₂S`, `\Delta s^2` → `Δs²`, `\pi` → `π`, `\rightarrow` → `→`, `\leq` → `≤`) cleanly on the fly.
  - **Multi-Chat Sessions & Live `Ctrl+F` Search**: Create multiple independent chat sessions (`Chats (N)` / `+ New` / `Ctrl+N`) inside every room and filter messages live with `Ctrl+F`.
  - **Instant KV-Cache Checkpoints (`Save KV` / `Load KV`)**: Snapshots and restores `libinfer`'s binary KV cache state (`infer_state_save` / `infer_state_load`) per chat session (`config/kv_<domain>_<thread>.bin`).
  - **Hardware & GGUF Memory Fit Inspector (`Hw` / `Hw & Fit`)**: Displays detected CPU SIMD (`NEON DOTPROD`, `AVX2`, `AVX-512`), physical/performance cores, GPU/VRAM, and pre-load GGUF RAM/VRAM fit diagnostics.
  - **Drag-and-Drop (`SDL_EVENT_DROP_FILE`)**: Drop any `.gguf` model onto the window to load it immediately, or drop any text/code file onto the window to analyze it in chat.

---

## Portable Runtime Folder Layout (Windows · Linux · macOS)

After compiling, CMake automatically bundles all required shared libraries (`.dll` / `.so` / `.dylib`), `config/settings.json`, and `models/` directly alongside the executable so the folder runs anywhere out-of-the-box:

```text
MedAI/
├── MedAI (.exe)                  # Main native executable
├── SDL3.dll / libSDL3.so / .dylib
├── SDL3_ttf.dll / libSDL3_ttf.so / .dylib
├── libinfer.so / infer_core.dll / .dylib
├── libllama.so / llama.dll / .dylib
├── libggml*.so / ggml*.dll / .dylib
├── config/
│   ├── settings.json             # Theme, context, threads, temperature
│   ├── history_medical.json      # Isolated per-room chat histories
│   ├── history_math.json
│   ├── history_physics.json
│   └── history_megascience.json
└── models/                       # Place any .gguf models here (auto-scanned on startup)
    └── biomistral-ggml-model-Q4_K_M.gguf
```

---

## Cross-Platform Build Instructions

### Prerequisites
- **C++20 Compiler**: MSVC 2022+ (Windows), GCC 11+ or Clang 15+ (Linux), Apple Clang 15+ (macOS)
- **CMake >= 3.21**
- **SDL3** and **SDL3_ttf**
- **`codeboxqc/libinfer`** (auto-detected if cloned at `../libinfer` or `./external/libinfer`, or pass `-DMEDAI_LIBINFER_DIR=/path/to/libinfer`)

### Linux (Ubuntu / Debian / ARM64 / x86_64)
```bash
# Configure (auto-detects ../libinfer if present, or specify -DMEDAI_LIBINFER_DIR=...)
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DMEDAI_LIBINFER_DIR=/path/to/libinfer

# Compile & bundle runtime .so libraries next to build/MedAI
cmake --build build -j$(nproc)

# Optional: create a clean portable distribution folder in ./dist
cmake --install build --prefix dist
```

### Windows (Visual Studio 2022 / vcpkg)
```powershell
# Install SDL3 and SDL3_ttf via vcpkg
vcpkg install sdl3:x64-windows sdl3-ttf:x64-windows

# Configure & build Release (all DLLs + config/ + models/ are copied next to MedAI.exe automatically)
cmake -S . -B build `
  -DCMAKE_TOOLCHAIN_FILE="C:/vcpkg/scripts/buildsystems/vcpkg.cmake" `
  -DMEDAI_LIBINFER_DIR="C:/path/to/libinfer"
cmake --build build --config Release --parallel

# Optional: stage portable release folder in .\dist
cmake --install build --config Release --prefix dist
```

### macOS (Apple Silicon / Intel)
```bash
brew install cmake ninja sdl3 sdl3_ttf

cmake -S . -B build -GNinja -DCMAKE_BUILD_TYPE=Release -DMEDAI_LIBINFER_DIR=/path/to/libinfer
cmake --build build -j
cmake --install build --prefix dist
```

---

## Configuration (`Cfg`) Reference

| Setting | Range (Step) | Lower Value | Higher Value | Recommended |
| :--- | :--- | :--- | :--- | :--- |
| **Temperature** | `0.00 – 1.50` (`0.05`) | Focused, deterministic, factual answers | Creative, varied phrasing (higher drift risk) | `0.20 – 0.35` |
| **Max Tokens** | `128 – 4096` (`256`) | Shorter, faster responses | Longer derivations, proofs & structured reports | `512 – 1024` |
| **Context Size** | `512 – 8192` (`512`) | Faster model load & lower RAM footprint | Remembers longer chats & larger loaded files | `2048 – 4096` |
| **CPU Threads** | `1 – 32` (`1`) | Leaves CPU headroom for other apps | Faster generation up to physical CPU core count | Match physical P-cores |

---

## Extending With Custom AI Specialist Rooms

Click **`+ New AI Room`** (or the **`+ Custom AI Room Builder`** card) directly on the startup Hub to create custom specialist rooms in the UI (`config/custom_domains.json`), or add built-in default rooms to `getDefaultAiDomains()` in [`src/core/AiDomain.hpp`](src/core/AiDomain.hpp).

---

## GitHub Actions Automated Releases

[`.github/workflows/build-release.yml`](.github/workflows/build-release.yml) builds portable archives (`MedAI-windows-x64.zip`, `MedAI-linux-x64.tar.gz`, `MedAI-linux-arm64.tar.gz`, `MedAI-macos-arm64.tar.gz`) with all runtime libraries bundled, and publishes/updates the **Latest Release** (`make_latest: true`) whenever a `v*` tag (such as `v1.0.0`) is pushed or triggered via workflow dispatch.

> **Disclaimer**: The Medical Doctor specialist room is strictly an offline educational reference tool and is never a substitute for professional medical advice, clinical evaluation, or diagnosis.
