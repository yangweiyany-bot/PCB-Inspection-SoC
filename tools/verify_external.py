"""Identify the production build inputs without invoking any vendor tools."""
import hashlib
from pathlib import Path

root = Path(__file__).resolve().parents[1]
inventory = (root / "docs/external.sha256").read_text().splitlines()
missing, changed = [], []
for line in inventory:
    expected, relative = line.split("  ", 1)
    path = (root / relative).resolve()
    if not path.is_relative_to(root):
        raise SystemExit("Refusing path outside repository")
    if not path.is_file():
        missing.append(relative)
    elif hashlib.sha256(path.read_bytes()).hexdigest() != expected:
        changed.append(relative)
print(f"{len(inventory)} external inputs, {len(missing)} missing, {len(changed)} different")
if missing or changed:
    for path in (missing + changed)[:8]:
        print(path)
    raise SystemExit("Production inputs incomplete. See docs/BUILD.md.")

