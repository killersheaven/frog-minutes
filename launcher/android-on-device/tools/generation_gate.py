from pathlib import Path
import json,time
from in_process_lift import generate
def run(root):
    root=Path(root); start=time.monotonic()
    actual=generate(root/'libKaeruMain.so',root/'private-generated',root/'tools')
    expected=json.loads((root/'tools/expected.json').read_text())
    matched=sum(actual.get(k)==v for k,v in expected.items())
    if actual!=expected:return f'FAIL: generation parity {matched}/{len(expected)}'
    return f'PASS: original input; exact generation {matched}/{len(expected)} ({time.monotonic()-start:.1f}s). No output executed.'
