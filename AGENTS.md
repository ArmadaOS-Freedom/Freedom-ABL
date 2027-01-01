# Freedom-ABL contributor instructions

Read the [ArmadaOS Freedom contribution guide](https://github.com/ArmadaOS-Freedom/armadaos-freedom/blob/main/CONTRIBUTING.md). Use [this repository’s issue forms](https://github.com/ArmadaOS-Freedom/Freedom-ABL/issues/new/choose) for bugs, features and device support. Link the issue in the PR with a closing keyword such as `Fixes #123`. Use [ArmadaOS Freedom Discussions](https://github.com/ArmadaOS-Freedom/armadaos-freedom/discussions) for general questions and early ideas.

## Before handoff

Inspect the complete diff, new files and public material before handing work to a human. Fix issues introduced by the change, recheck the diff and rerun affected checks.

1. **Repository hygiene.** Keep the diff focused. Exclude local configuration, build output, temporary logs and unused files.
2. **Documentation hygiene.** Update the existing guide that owns the behavior. Remove stale directions and put verification evidence in the PR.
3. **Defensive programming.** Keep checks tied to real failures and preserve diagnostics. Before adding or tightening a security restriction, explain the risk, proposal and affected workflows. Get explicit maintainer approval.
4. **Change scope.** Reuse existing implementations. Keep speculative abstractions, options, dependencies and unrelated refactors out of the diff.
5. **Commit hygiene.** Credit the real authors. Preserve licenses, source notices and upstream patch trailers. Omit tool branding and AI credits from newly written content. Answer AI-use fields separately.
6. **Comments.** Explain non-obvious constraints. Remove comments that repeat the code or describe obsolete behavior.
7. **Redaction.** Remove credentials, device identifiers, personal data and private paths from public text and attachments. Retain the details needed to reproduce the issue.
8. **Directory layout.** Follow this repository’s structure and naming. Explain the need for a new top-level directory and get maintainer approval first. After moves, update references to old paths in code, builds, packaging and docs.

## Repository layout

- Use `entry/` and `port/` for firmware entry and platform support, `menu/` and `theme/` for the menu, and `src/efi/` and `device/` for boot logic and board support.
- Use `check/` for host verification and `src/tests/` for EFI test sources. Preserve OpenABL credit in [menu/CREDITS.md](menu/CREDITS.md) and third-party notices under `LICENSES/` and `deps/`.

## Verification

- Run `make test` for host verification under the prerequisites in [the build guide](docs/build.md). The board build also runs the checks that need deployment inputs. CI covers shell syntax and offline USB diagnostics.
- Distinguish host checks and menu previews from builds tested on a device. Report applicable model and firmware versions when hardware testing was performed.
