"""Check the frozen checkpoint against round 32's prespecified independent match criteria."""
import argparse
import hashlib
import json
from pathlib import Path

from league30 import panel
from league30_report import report


def input_rate_ok(group):
    return 1.2 <= group['presses'] <= 2.1 and group['defense_presses'] <= 2.2


def verify(root):
    selection = json.loads((root / 'selection.json').read_text())
    agent = Path(selection['file'])
    if hashlib.sha256(agent.read_bytes()).hexdigest() != selection['sha256']:
        raise ValueError('The checkpoint differs from the frozen selection')
    arm = selection['arm']
    results = {stage: report(root / stage, stage, arm) for stage in ('independent', 'roster', 'timed')}
    independent, roster = results['independent'], results['roster']
    transfer_chars = [char for char, _, _ in panel('independent')[2:]]
    other_chars = [char for char, _, _ in panel('roster')]
    gains = {
        'transfer_hp': [c for c in transfer_chars if independent[c]['delta'][1] > 0],
        'roster_hp': [c for c in other_chars if roster[c]['delta'][1] > 0],
    }
    checks = {}
    for name, group in [('challengers', independent['target']), ('transfer', independent['transfer']),
                        ('roster', roster['all'])]:
        checks[f'{name}_wins'] = group['wins'] > group['base_wins']
        checks[f'{name}_hp_lower_bound'] = group['ci95'][1][0] > 0
    checks.update(majority_transfer=len(gains['transfer_hp']) > len(transfer_chars)/2,
                  majority_roster=len(gains['roster_hp']) > len(other_chars)/2,
                  omitted_characters_hp=independent['added_characters']['delta'][1] > 0,
                  independent_input_rate=input_rate_ok(independent['all']),
                  roster_input_rate=input_rate_ok(roster['all']))
    return dict(arm=arm, sha256=selection['sha256'], passed=all(checks.values()),
                checks=checks, improved_characters=gains, panels=results)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    print(json.dumps(verify(parser.parse_args().root), indent=2))
