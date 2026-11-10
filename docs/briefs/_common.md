# Rules shared by every brief (append this block to each agent prompt)

- Repository root = your worktree. `CLAUDE.md` is loaded automatically. Read only the
  `docs/PLAN.md` sections named in your brief.
- Build: `powershell -ExecutionPolicy Bypass -File tools/build.ps1 [-Target <t>] [-Test <ctest regex>]`.
  It loads MSVC, configures preset `default` (RelWithDebInfo, static, vcpkg) on first run, and
  prints only errors. The first configure in a new worktree restores Qt/OpenCV/qtimageformats from the
  vcpkg binary cache (a few minutes). If the log shows Qt being compiled from source
  ("Building qtbase"), stop and report: the cache is broken.
- Run builds longer than 2 minutes in the background. Never paste full logs.
- Contracts in `src/common/` are frozen: never edit them. If one is insufficient, stop that part
  and report the exact change you need.
- Only edit files you own (listed in your brief). If you need a change elsewhere, report it.
- Commit after each numbered step on your branch, plain English message, ending with the line
  `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`. Never push, never merge.
- Code, comments, docs and commit messages: normal complete English. Chat and report: caveman.
- Final report, max 15 lines: steps done (commit hashes), test names with pass/fail, open
  issues, changes needed outside your ownership. No code, no narration.
