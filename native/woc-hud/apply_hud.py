#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Apply the Cockpit+ borderless-HUD patch onto a fetched idrive-apps tree.

The patch itself is hud_extract.patch, gzipped and base64-encoded in
patch.b64 next to this script (so the fork stays compact). Run it after
native/fullview-patch.js has patched the same tree.

    python3 native/woc-hud/apply_hud.py /tmp/up/idrive-apps
"""
import base64
import gzip
import json
import os
import subprocess
import sys

VERSION = "2.9.9"


def main():
    if len(sys.argv) != 2:
        sys.stderr.write("usage: apply_hud.py <idrive-apps-dir>\n")
        return 2
    root = os.path.abspath(sys.argv[1])
    here = os.path.dirname(os.path.abspath(__file__))
    woc = os.path.join(root, "native", "waze-on-cluster")
    if not os.path.isdir(woc):
        sys.stderr.write("apply_hud: no native/waze-on-cluster in %s\n" % root)
        return 2
    with open(os.path.join(here, "patch.b64"), "r", encoding="ascii") as f:
        blob = "".join(f.read().split())
    patch = gzip.decompress(base64.b64decode(blob))
    r = subprocess.run(["git", "apply", "--whitespace=nowarn", "-"], cwd=root, input=patch)
    if r.returncode != 0:
        sys.stderr.write("apply_hud: git apply failed\n")
        return 1
    comp_path = os.path.join(woc, "component.json")
    with open(comp_path, "r", encoding="utf-8") as f:
        comp = json.load(f)
    comp["version"] = VERSION
    with open(comp_path, "w", encoding="utf-8", newline="\n") as f:
        f.write(json.dumps(comp, indent=2) + "\n")
    print("apply_hud: borderless HUD patch applied; waze-on-cluster %s" % VERSION)
    return 0


if __name__ == "__main__":
    sys.exit(main())
