#!/usr/bin/env python3
"""Regenerate the five pinned-core event drafts, without a database or build."""
import argparse
from pathlib import Path
import subprocess
import sys
import plan_rows_forever as P

ROOT = Path(__file__).resolve().parents[2]
SPECS = {
    'scholomance': (90, '2026_11_23_24_tortoisebots_plan_scholomance.sql'),
    'stratholme_live': (91, '2026_11_23_26_tortoisebots_plan_stratholme_live.sql'),
    'dire_maul_east': (92, '2026_11_23_13_tortoisebots_plan_dire_maul_east.sql'),
    'dire_maul_west': (93, '20261104050000_world.sql'),
    'stratholme_undead': (94, '20261104030000_world.sql'),
}
SOURCE = {'dire_maul_west': 'turtle-agent 4ea1333 dungeons/dire_maul_west.json',
          'stratholme_undead': 'turtle-agent 1b9a5c6 dungeons/stratholme_undead.json'}


def generate(destination):
    destination = Path(destination)
    destination.mkdir(parents=True, exist_ok=True)
    for name, (number, source) in SPECS.items():
        output = destination / f'2026_12_03_{number}_tortoisebots_plan_{name}.sql'
        if name in SOURCE:
            subprocess.run([sys.executable, str(ROOT/'forever/tools/plan_rows_forever.py'),
                            '--from-steps', '--plan', name, '--sql', str(ROOT/'data/sql/world'/source),
                            '--source', SOURCE[name], '--out', str(output)], check=True, capture_output=True)
        else:
            tables = P.parse_sql((ROOT/'forever/sql/world'/source).read_text())
            P.write(str(output), ['-- Event-corrected static draft. Regenerate with forever/tools/regenerate_high_plans.py.'],
                    tables['ai_dungeon_plan'][1][0], tables,
                    tables['ai_dungeon_step'][1], tables['ai_dungeon_step_unit'][1])


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out-dir', type=Path, default=ROOT/'forever/sql/world')
    generate(parser.parse_args().out_dir)
