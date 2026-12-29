# Developing MasterLab

Review the [source map](docs/ARCHITECTURE.md) and the [build guide](docs/BUILD.md). Create a separate build directory per compiler and target. Keep changes focused so a reviewer can reproduce a failure and evaluate the fix.

- Include a short reproduction, expected behavior, OS, compiler and sample rate for audio changes. Report the exact device, buffer and sample rate for driver issues. Remove serial numbers and personal paths.
- Add a deterministic test to `tests` and register it in CMake. Cover rollback, cancellation and old project files when changing storage or editing.
- Keep file access and blocking work outside real-time audio processing. Check latency, seeks, loops, bypass, the first and last blocks and offline output.
- Update both languages and the illustrated guides for visible changes. Check small windows and test the software renderer. Keyboard commands should remain discoverable.
- For changes to control commands, update the catalog, CLI example, permission checks and both control manuals. Never enable live access by default.
- Use synthetic input and the included test plug-ins. Keep user projects, recordings, external plug-ins and model weights out of the repository.

Before sharing, examine `git diff --cached` and run `node tools/audit-source.mjs`. For a committed tree, run `node tools/audit-source.mjs HEAD`. This optional maintainer check validates the staged file list, source archives, example JSON and local guide links. It looks for common secrets and local paths. Review the content and screenshots manually as well.

For release preparations see [the checklist](docs/RELEASE.md).
