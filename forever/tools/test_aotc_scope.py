#!/usr/bin/env python3
"""The scraper's scope rules, run under node against the shipped scrape.js.

  python3 forever/tools/test_aotc_scope.py        (no browser, no server, no scraped data)

The checks are in forever/tools/aotc/scope_check.js: only the four PvP rulesets may be scraped or filed, a capture is
accepted only when the result rows themselves show they were rendered for exactly the requested ruleset (a delayed
refresh is waited for, a failed refresh times out, a page naming another scope stops it), and a Normal or Roleplay
realm is refused. They need node but no packages or DOM; the repository is only read, so a read-only checkout is fine.
"""
import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCRAPE = os.path.join(ROOT, 'tools', 'aotc', 'scrape.js')
CHECK = os.path.join(ROOT, 'tools', 'aotc', 'scope_check.js')


def main():
    node = shutil.which('node')
    if not node:
        # the repository's other node checks skip the same way; the converter suite still covers the file formats
        print('test_aotc_scope: SKIP (node is not installed; the scraper scope checks need node)')
        return 0
    run = subprocess.run([node, CHECK, SCRAPE], capture_output=True, text=True, cwd=ROOT, timeout=120)
    out = run.stdout.strip()
    if out:
        print(out)
    if run.returncode != 0:
        err = run.stderr.strip()
        if err:
            print(err)
        print('test_aotc_scope: FAIL')
        return 1
    print('test_aotc_scope: PASS')
    return 0


if __name__ == '__main__':
    sys.exit(main())
