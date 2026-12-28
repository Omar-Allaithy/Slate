# Contributing to Slate

Thanks for contributing! Slate uses standard Git & GitHub conventions so every change is traceable and every version can be rolled back cleanly.

## Running Locally
```bash
python3 -m slate.main
```
Requires Python 3.10+, `PyQt6`, and `poppler` (`pdftoppm`, `pdfinfo`).

## Git Workflow
- `main` holds working, tested code.
- Use focused commits with clear prefixes:
  - `feat:` new feature
  - `fix:` bug fix
  - `refactor:` internal cleanup without behavior change
  - `docs:` README, changelog, comments
  - `chore:` packaging, build scripts, config

## Versioning & Releases
1. Update version in `pyproject.toml`, `packaging/PKGBUILD`, and `CHANGELOG.md`.
2. Commit and create an annotated tag:
   ```bash
   git tag -a vX.Y.Z -m "Slate vX.Y.Z"
   git push origin main --tags
   ```
3. Build release packages (`dist/slate-X.Y.Z.tar.gz` and `dist/slate-whiteboard-X.Y.Z-1-any.pkg.tar.zst`).
4. Publish the GitHub Release attaching both artifacts with release notes from `CHANGELOG.md`.
