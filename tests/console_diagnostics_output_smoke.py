#!/usr/bin/env python3
"""Verify console time/level/channel layout, opt-in ANSI and plain redirects."""
import os
import re
import subprocess
import sys

binary=sys.argv[1]
env=os.environ.copy()
for name in ("FORCE_COLOR","CLICOLOR_FORCE","NO_COLOR","CLICOLOR"):
    env.pop(name,None)

def run(**updates):
    settings=env.copy()
    settings.update(updates)
    process=subprocess.run(
        [binary,"--probe"],capture_output=True,check=True,
        env=settings,timeout=12)
    return process.stderr.decode("utf-8","replace")

plain=run()
lines=plain.splitlines()
assert len(lines)==2, repr(plain)
pattern=r"^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d\.\d{3}Z \[(INFO|WARN)\] \[([\w.]+)\] \[pid:\d+ tid:\d+\] .+"
assert all(re.match(pattern,line) for line in lines),repr(plain)
assert "[INFO] [engine.assets]" in lines[0],repr(plain)
assert "[WARN] [qt]" in lines[1],repr(plain)
assert "\x1b[" not in plain,repr(plain)
colored=run(FORCE_COLOR="1")
assert "\x1b[" in colored and "[INFO]" in colored and "[WARN]" in colored,repr(colored)
disabled=run(FORCE_COLOR="1",NO_COLOR="1")
assert "\x1b[" not in disabled,repr(disabled)
print("console_diagnostics_output_smoke: PASS (timestamps, ANSI, NO_COLOR)")
