# CLAUDE.md

## Project state

This repository holds a working Python CLI (`anonymize.py`, `auto_anonymizer/`) that detects and
redacts sensitive data in screenshots (RapidOCR + regex rules + local Ollama vision model).

It is being turned into a **native Windows screenshot app in C++ / Qt 6** (Greenshot-like:
PrintScreen → region selection → editor with annotation tools + OCR/AI redaction → copy/save,
tray icon). Planning is finished and approved by the user.

**Orchestrator: read [docs/PLAN.md](docs/PLAN.md) entirely before doing any work.** It contains
every requirement, every decision with its reasoning, the environment state, the architecture,
the milestones (M0–M5), the verification steps, the known pitfalls and the progress log (§10).
**Coding agents read only the `docs/PLAN.md` sections named in their brief.**

## Rules for every session

- Follow `docs/PLAN.md`. Do not re-open decisions recorded there (stack, packaging, scope) unless
  the user asks.
- Keep the **Progress log** (§10 of `docs/PLAN.md`) current: update it after every merged work
  package, not only at the end of the session (see "Running out of tokens" below).
- Toolchain: the user wants Claude to install tools, but **every installed item must be logged in
  `docs/TOOLCHAIN.md` at install time** (name, source/winget id, exact version, path, size, env
  vars) **with the exact uninstall command**. Tell the user which install command will run before
  running it (VS Build Tools triggers a UAC prompt).
- The Python code is the functional spec and test oracle for the C++ port; keep it runnable
  (it moves to `python/` in milestone M0).
- Platform is Windows only. Shells available: PowerShell 5.1 and Git Bash.
- Important facts go into files (`docs/PLAN.md`, briefs, commits), never only into chat: chat
  history can be compacted or lost.

## Documentation duty (user requirement, applies to every session)

`docs/PLAN.md` §10 must always let a brand-new session continue the work without this
conversation. Concretely:

- §10 always contains an up-to-date **"Next steps"** list: ordered, concrete actions with the
  exact commands, file paths and checks, plus its "Last updated" date and commit.
- Update §10 (History line, Running work packages, Next steps) **before every commit**, and in
  any case before ending a turn that changed the project state (install, build result, merge,
  agent started or finished, decision taken with the user). A commit whose §10 is stale is not
  allowed.
- Anything running in the background (builds, agents) is described in §10 with how to check it
  and how to restart it, using paths inside the repository (never only a session scratchpad
  path: it is lost with the session).
- Decisions taken with the user go into the relevant `docs/PLAN.md` section (§3 for product
  decisions) the same turn; installs go into `docs/TOOLCHAIN.md` at install time.
- After a commit, push the branch unless the user said otherwise, so the docs are not only local.

## Agentic workflow

### Roles

- **Orchestrator** = the main session. It plans, writes agent briefs, owns shared files, merges
  branches, runs the full build and tests, and updates `docs/PLAN.md` §10. It does not write
  module code while agents are running, except to fix merge conflicts.
- **Coding agents** = subagents that write code. Each implements one work package.
- **Read-only helpers** = subagents that only search or review. They never edit files.

### Hard limits (set by the user)

- At most **3 coding agents running at the same time**.
- Every coding agent runs on **Opus 5.5 with MEDIUM effort**: Agent tool `model: "opus"`,
  `effort: "medium"`. No other model or effort for coding agents.
- Every coding agent runs with `isolation: "worktree"`. It has its own checkout and branch, so
  agents never write to the same working tree.
- Two agents never own the same file. If a work package needs a change in a file it does not
  own, the agent stops and reports it. The orchestrator then makes that change or reassigns it.

### Read-only helpers (outside the 3-agent cap)

Cheap models do the reading so Opus only writes code. At most 2 helpers run at the same time,
and they never edit files.

| Task | Agent type | Model |
|---|---|---|
| Find where something is defined or used, map a folder | `caveman:cavecrew-investigator` or `Explore` | `haiku` |
| Review a diff or branch before merge | `caveman:cavecrew-reviewer` | `sonnet` |

Coding agents may start helpers too, and the cap of 2 counts helpers from all agents together.
The orchestrator and coding agents never use a helper for a lookup that one `Grep` or `Read` call
answers.

### Starting agents

- Start every agent **fresh** with a self-contained brief. Never use `subagent_type: "fork"`:
  a fork copies the whole orchestrator conversation into the agent.
- `isolation: "worktree"` creates the agent worktree from the local `main` branch, NOT from the
  feature branch (`main` was fast-forwarded to the verified app on 2026-11-11, see `docs/PLAN.md`
  §10; it may still lag behind later feature work). Every agent prompt must therefore start
  (after `/caveman`) with:
  "First, in your worktree, run `git merge --ff-only <feature-branch tip commit>`."
- Save each brief to `docs/briefs/<package-id>.md` (e.g. `docs/briefs/M3-detect.md`) **before**
  starting the agent, and pass its content as the prompt. A saved brief lets a work package be
  restarted after an interruption.

### Token economy (caveman)

- Every agent brief starts with the line `/caveman`. The agent then uses caveman style for its
  chat output and its final report.
- `/caveman ultra` (strongest level) was tested on 2026-11-10: the `ultracave` skill is NOT
  available to subagents, so briefs use `/caveman`. If `ultracave` becomes available later,
  switch the first line of the briefs to `/caveman ultra`.
- Do not use `wenyan` (classical Chinese). It costs precision on English code names and errors,
  and the user requires unchanged output quality.
- Caveman applies to chat and reports only. Code, code comments, docs, commit messages, test
  names and error messages stay normal, complete English (caveman rule: anything persisted
  outside chat is written in plain prose).
- Exact identifiers, paths, commands, numbers and error lines are always copied verbatim, never
  compressed.
- Reports give test names and pass/fail, not code. The orchestrator reads diffs only where a test
  failed or a contract file changed.

### File ownership per phase

Shared files are owned by the orchestrator only: root `CMakeLists.txt`, `CMakePresets.json`,
`vcpkg.json`, `triplets/**`, `resources/app.*`, `src/app/**`, `src/common/**` (shared
contracts), `src/ui/**` (theme, style, icons, color button), `tools/**` (dev build script,
`ui_preview`), `tests/CMakeLists.txt`, `tests/test_common.cpp`,
`python/make_golden.py`, `tests/golden/**`, `docs/**`, `CLAUDE.md`, `.gitignore`.
Each module has its own `src/<module>/CMakeLists.txt`, owned by that module's agent. The root
`CMakeLists.txt` already calls `add_subdirectory` for every module (prepared in M0).

| Phase | Who | Owns |
|---|---|---|
| M0 toolchain + skeleton + contracts + golden tests | Orchestrator alone | Everything. Freezes the shared contracts in `src/common/` and the golden test data in `tests/golden/`. |
| M1 / M2 / M3 in parallel | Agent A: capture | `src/capture/**`, `tests/capture/**` |
| | Agent B: editor | `src/editor/**`, `tests/editor/**` |
| | Agent C: detection port | `src/detect/**`, `tests/detect/**`, `resources/models/**`, `python/compare_detection.py` |
| M4 + M5 in parallel | Agent D: integration (M4) | `src/editor/analysis/**`, `src/detect/AnalysisWorker.*`, `tests/editor/analysis/**` |
| | Agent E: settings + release (M5) | `src/settings/**`, `tests/settings/**`, `scripts/**` |
| Verification | Orchestrator | Full build, `ctest`, parity script, E2E checklist. |

Size each work package so one agent run can finish it. Split a large package into ordered steps
in its brief (e.g. editor: B1 canvas + items + tools + undo; B2 crop/scale/expand + copy/save).
The agent commits after each step.

Contracts frozen in M0 (in `src/common/`), so agents can work without waiting for each other:

- `Box`, `Word`, `OcrLine` types (fields as in `python/auto_anonymizer/models.py`).
- `AppSettings`: every settings key with its type and default (list in `docs/PLAN.md` §3.15).
- `EditorWindow` entry point: `openEditor(const QImage&)`, used by capture and the tray.
- `Detector` API: `Detection detect(const QImage&, const DetectOptions&, const CancelToken&,
  ProgressCallback)`.
- `RedactionSpec`: what the editor needs to create a redaction object from a `Box`.

Changing a contract after M0 is the orchestrator's job only. It merges the change first, and
running agents rebase onto it.

### Tests first (golden files)

In M0 the orchestrator writes `python/make_golden.py`. It runs the Python pipeline functions
and writes their expected outputs as JSON into `tests/golden/`:

- `rules.find_matches` on a list of test strings (including Unicode `\w` cases).
- `detect._find_spans` (exact, whitespace-insensitive and fuzzy cases), `_parse_json`,
  `_norm_category`.
- `ocr.span_to_box` on sample lines with word boxes.
- `redact.merge_boxes` and the pixelated output of `_pixelate` (PNG) on fixed inputs.
- `ocr.run_ocr` on every `samples/*` image (OCR lines + word boxes).

The C++ tests in `tests/detect/` load these files and compare. Agent C's acceptance criterion is
"all golden tests pass". It fixes failing tests instead of debugging the whole pipeline.

### Agent brief template

Each brief is self-contained, so the agent does not need to explore:

The briefs for M1–M5 are already written in `docs/briefs/` (M0). Every agent prompt = the
brief file + the shared rules in `docs/briefs/_common.md`. A new brief follows this template:

1. `/caveman`
2. Goal: one sentence, plus the `docs/PLAN.md` sections to read (only those).
3. Branch / worktree to start from (for a restart: the branch of the interrupted run).
4. Owned files (exact globs) and files it must not touch.
5. Contracts to use (header paths).
6. Python spec files to port, if any (exact paths), and the golden files to satisfy.
7. Ordered steps. Commit after each step with a normal English commit message.
8. Acceptance criteria: the build target and the exact `ctest -R <name>` tests that must pass.
9. Report format: at most 15 lines. Changed files, test names with pass/fail, open issues, and
   any needed change outside its ownership. No narration, no code.

### Build and test output discipline

- Static Qt and the other vcpkg packages are built **once in M0**, in the background, before any
  agent starts. All worktrees reuse them through the vcpkg binary cache
  (`%LOCALAPPDATA%\vcpkg\archives`). If a worktree starts rebuilding Qt from source, stop and
  fix the cache setup.
- Run any command expected to last more than 2 minutes in the background (`run_in_background`),
  and do other work meanwhile (e.g. write contracts while Qt builds).
- Normal way to build and test: `powershell -ExecutionPolicy Bypass -File tools/build.ps1
  [-Preset default|release] [-Target <t>] [-Test <ctest regex>] [-Reconfigure]`. It loads the
  MSVC environment, writes full logs to `build/<preset>-*.log` and prints only errors.
  Dependencies are release-only (triplet `x64-windows-static-release`): never build `Debug`.
- Manual equivalent, output sent to a log file showing only errors:
  `cmake --build build *> build.log; Select-String -Path build.log -Pattern 'error' | Select-Object -First 20`
  (PowerShell), or `cmake --build build > build.log 2>&1; grep -m 20 -i error build.log` (Git Bash).
- Run tests with `ctest --test-dir build -R <pattern> --output-on-failure`, never the full verbose log.
- Never paste whole files or whole logs into reports.

### Merge procedure (orchestrator)

1. Each agent ends with a commit on its own worktree branch.
2. A `cavecrew-reviewer` helper (Sonnet) reviews the branch diff first.
3. The orchestrator merges the branches one at a time into the feature branch, in this order:
   detect, then editor, then capture (contracts are already there since M0). After each merge it builds and runs
   `ctest` before the next merge.
4. Review with `git diff --stat` first, then read only the hunks that touch contracts, failed
   tests, or reviewer findings.
5. Update `docs/PLAN.md` §10 right after each merge.

### Between phases

When a phase is merged and §10 is updated, the orchestrator tells the user to start a new session
(or `/clear`) for the next phase. The new session reads `CLAUDE.md` and `docs/PLAN.md` §10 and
continues. Long conversation history is not needed and costs tokens on every turn.

## Running out of tokens

Two different things can run out:

1. **Context window (one conversation gets too long).** Claude Code compacts the conversation
   automatically and the work continues. Only facts written in files are guaranteed to survive
   compaction, hence the rule "facts go into files".
2. **Usage limit (plan quota reached).** Every session stops, orchestrator and agents alike,
   possibly in the middle of a step. Work resumes when the quota resets.

To make an interruption cheap at any moment:

- **Agents commit after every step** of their brief, on their worktree branch. A worktree that
  contains changes is kept, so committed work survives an interruption.
- **Before starting agents**, the orchestrator records in §10 one line per running package:
  package id, brief file, branch name, worktree path, state `running`.
- **After each merge**, §10 is updated (state `merged`).
- Prefer several small packages over one large one. An interruption then costs at most one step.

### Resume procedure (new session after an interruption)

1. Read `CLAUDE.md` and `docs/PLAN.md` §10.
2. For each package still marked `running`, check its branch: `git log --oneline main..<branch>`
   and `git -C <worktree> status --short`.
3. If the worktree has uncommitted changes, commit them as `WIP: <package-id> (interrupted)`.
4. Restart the package with its saved brief from `docs/briefs/`, adding at the top:
   "Resume. First run `git merge --ff-only <old-branch>` in your new worktree. Steps already
   committed: <list from git log>. Continue from step N." The new agent gets a fresh worktree,
   and the fast-forward merge brings in the interrupted run's commits.
5. Update §10.

If a usage limit is near (the user says so, or `/usage` in a terminal shows it), finish the
current step, commit, update §10, and do not start new agents.
