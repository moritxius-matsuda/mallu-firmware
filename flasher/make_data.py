#!/usr/bin/env python3
"""Writes flasher/data/flash-boards.json for the DM-1701 part of the flasher.

The board table and the Baofeng firmware file profiles come from RadioFoundry's rfoundry tool in the dm1701
submodule, the same data its own web installer uses. Run from the repository root after
`git submodule update --init dm1701`.
"""
import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "dm1701", "site"))
from rfoundrysite import repo  # noqa: E402

data = repo.flash_boards()
for unused in ("c7000", "f4stub"):	# other radios' loaders
	data.pop(unused, None)
out = os.path.join(ROOT, "flasher", "data", "flash-boards.json")
os.makedirs(os.path.dirname(out), exist_ok=True)
with open(out, "w") as f:
	json.dump(data, f, separators=(",", ":"))
print("wrote", out, os.path.getsize(out), "bytes")
