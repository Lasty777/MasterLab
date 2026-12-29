# Release checklist

## Before changing repository visibility

- Confirm the owner intends to publish this revision. Visibility and licensing are separate decisions. Record the owner's chosen license for the original project and update the README before inviting reuse.
- Review every branch, tag and commit to be made visible, including author metadata. Check issue attachments, logs and images for user names, private paths, credentials and recordings. The source audit utility examines a single tree per invocation.
- Verify the source and terms for the bundled fonts, icons, source archives, plug-in interfaces and the separately fetched model. Keep the matching notices, licenses, build options and source packages available with the release. Review trademarks and distribution rights for the intended countries and channels.
- Avoid committing signing identities, private keys, installers, licensed plug-ins or third-party media. Use synthetic fixtures for screenshots and test reports.

## Reproducible checks

1. Run `node tools/audit-source.mjs HEAD` from a clean checkout. For an independent package check on Linux, run `sha256sum -c SHA256SUMS` inside `third_party/packages`.
2. Build the target and matching converter using [BUILD.md](BUILD.md). Check the actual content of the release folder, including both Windows host binaries, the helper, controller, conversion tool, optional modules, fonts, guides and licenses.
3. Run CTest and the hidden-window integration test with a short local video containing a synthetic test tone. Verify import, saved-project reopening, conversion, CPU and accelerated render paths and sample-rate changes.
4. Use `node tools/render-guides.mjs build/bin/MasterLab build/guide-images` to regenerate the guide images from a trusted build. On Windows include the .exe suffix. Inspect the results before replacing the PNGs in assets. Extra arguments select individual scenes, for example `navigator pluginlog`.
5. Check native plug-in discovery, editor, preset recall, automation, host recovery and offline rendering. Check at least one independent plug-in on each supported architecture. Repeat audio input and output checks with the actual hardware to be supported.
6. Test Windows setup, the extracted portable folder, Linux packages on the supported distributions and both macOS slices. Use a disposable user profile for installation tests. Verify signing and notarization on the appropriate systems and document any missing validation.
7. Compute SHA-256 digests of the final packages after signing. Compare a clean download against the digests. Ship clear platform notes, changes, known limitations and the tested source revision.
