# AGENTS.md — KraxFW & Multi-Repo Git Guide

Read this before running `git`, `gh`, or editing the language/VM across repos.

## 1. Organization & Visibility Rules (CRITICAL)

Everything lives under the **`Kraxapp`** GitHub organization with **strictly separated visibility**:

| Repo | Visibility | Local Path | Role |
| --- | --- | --- | --- |
| [`Kraxapp/KraxFW`](https://github.com/Kraxapp/KraxFW) | **PUBLIC** | `.` (`hydradev/`) | ESP32-S3 firmware for M5Stack Cardputer-Adv |
| [`Kraxapp/krax-lang`](https://github.com/Kraxapp/krax-lang) | **PUBLIC** | `lang/` (git submodule) | Zero-dep KraxLua / KraxASM / KBC1 compiler, ISA, disassembler, emulator, C++ codegen |
| [`Kraxapp/krax`](https://github.com/Kraxapp/krax) | **PRIVATE** | `krax/` (nested repo, gitignored by `KraxFW`) | Cloud backend (Cloudflare Workers, D1, R2) + web studio (`krax.app`) |
| [`Kraxapp/.github`](https://github.com/Kraxapp/.github) | **PUBLIC** | *(org profile repo)* | Public showcase README & brand assets for `github.com/Kraxapp` |

**Hard rules:**
- **NEVER** change `Kraxapp/krax` to public.
- **NEVER** reference internal details, private URLs, secrets, or code from `krax/` inside `KraxFW`, `krax-lang`, or `.github`.
- **NEVER** copy or commit `.dev.vars`, tokens, private keys, or user data anywhere.
- **NEVER** commit stray local folders/files (`output/`, `desingskills/`, `.cache/`, `.playwright-cli/`, `compile_commands.json`, `weppy-project-sync/`). Check `git status` before staging; do not blindly run `git add -A`.

---

## 2. Where `krax-lang` Lives (Submodules)

`Kraxapp/krax-lang` is the **single source of truth** for the language, ISA, and bytecode format. It is mounted as a git submodule in **both** consumers:

- Firmware: `hydradev/lang/` → `https://github.com/Kraxapp/krax-lang.git`
- Platform: `hydradev/krax/shared/kraxvm/` → `https://github.com/Kraxapp/krax-lang.git`

### How to change the language / ISA / compiler / opcodes / syscalls

Always follow this exact order so pointers never break:

1. Edit inside `lang/` (keep `krax-lang` **zero-dependency** with **no `../` imports**).
2. Commit and push **`krax-lang` first**:
   ```powershell
   git -C lang status
   git -C lang add <files>
   git -C lang commit -m "feat: ..."
   git -C lang push origin main
   ```
3. If `isa.ts` changed, regenerate `src/vm/KbcFormat.hpp` in `KraxFW`:
   ```powershell
   node --experimental-strip-types lang/scripts/gen-kbc-format.mjs --out src/vm/KbcFormat.hpp
   ```
4. Update the submodule pointer in **`KraxFW`**, verify firmware build, commit & push:
   ```powershell
   git add lang src/vm/KbcFormat.hpp <other firmware files>
   git commit -m "chore: bump lang submodule to <short-sha>"
   git push origin main
   ```
5. Fast-forward the submodule in **`krax/`**, run `npm run check`, commit & push:
   ```powershell
   git -C krax/shared/kraxvm fetch origin main
   git -C krax/shared/kraxvm merge --ff-only origin/main
   # Run npm run check in krax/
   git -C krax add shared/kraxvm <other krax files>
   git -C krax commit -m "chore: bump kraxvm submodule to <short-sha>"
   git -C krax push origin main
   ```

> **Cloning fresh:** use `git clone --recurse-submodules https://github.com/Kraxapp/KraxFW.git` (or run `git submodule update --init --recursive`).

### Common Git Pitfalls to Avoid

- Do **not** commit changes inside `KraxFW` or `krax` pointing to an unpushed `krax-lang` commit — other machines / CI won't be able to fetch it.
- Do **not** run `git` commands in `hydradev/` expecting them to affect `krax/` (it's a separate nested repo, ignored by `KraxFW/.gitignore`). Always pass `git -C krax ...` or `git -C lang ...`.
- Do **not** force-push `main` or rewrite published history without explicit user approval.
- Do **not** merge/commit unrelated pre-existing working tree changes that you didn't make without checking first.
- Keep commit messages concise and conventional (`feat:`, `fix:`, `chore:`, `docs:`).

---

## 3. Windows Tool Paths

If tools are missing from `PATH` in PowerShell, prepend:
```powershell
$env:PATH = "C:\Program Files\Git\cmd;C:\Program Files\GitHub CLI;C:\Program Files\nodejs;C:\Users\amnesia\.platformio\penv\Scripts;$env:PATH"
```

Note: This shell is Windows PowerShell 5.1 — use `;` instead of `&&`/`||`.

---

## 4. Required Verification Before Finishing

Run the checks relevant to the repos you touched:

- **`KraxFW` (header sync):**
  ```powershell
  node --experimental-strip-types lang/scripts/gen-kbc-format.mjs --out src/vm/KbcFormat.hpp --check
  ```
- **`KraxFW` (firmware build):**
  ```powershell
  pio run -e cardputer-adv
  ```
  (Note: a clean build does **not** prove hardware runtime behavior — say clearly if something wasn't flashed/tested on a physical Cardputer-Adv.)
- **`krax` (typecheck + Vite build + kbc check + tests):**
  ```powershell
  npm --prefix krax run check
  ```

---

## 5. Architecture Notes

- `src/vm/KraxVm.{hpp,cpp}` and `src/vm/KraxVmBridge.cpp` implement the on-device KBC1 VM (`44` opcodes `0x00..0x2B`, syscalls `0x0001..0x006D`, `128` DisplayList ops, permission mask enforcement, UTF-8 `str.sub`).
- `src/core/JsonMini.hpp` and `src/core/UsbProvisioner.cpp` handle USB-C CDC v2 NDJSON provisioning and zero-button USB-OTA (`sha256` required for `ota_begin`, `crc32` required for `addon_commit`).
- Firmware is strictly USB-first with no background cloud polling.
