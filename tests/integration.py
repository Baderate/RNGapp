"""Black-box checks of the same generation entry point used by the GUI."""
from pathlib import Path
import hashlib
import json
import subprocess
import sys
import ctypes
import tempfile

ROOT = Path(__file__).resolve().parents[1]
EXE = ROOT / 'x64' / 'Release' / 'RNGapp.exe'
WORK = ROOT / 'tests' / 'work'
EXPECTED = {
    'road_network.csv', 'road_network.json', 'road_nodes.csv', 'road_edges.csv',
    'road_edge_points.csv', 'road_coverage.bmp', 'road_coverage_closed.bmp',
    'road_skeleton.bmp', 'road_topology.svg', 'road_edges_simplified.csv',
    'road_edge_points_simplified.csv', 'road_geometry_comparison.svg',
    'road_track_fit_points.csv', 'road_track_fit_summary.csv',
}
INPUTS = [
    Path(r'D:\datasave\20261106_1\Project001_2026-11-06-15-39-19_2026-11-06-18-29-04.csv'),
    Path(r'D:\datasave\20261106_2\Project002_2026-11-06-16-18-15_2026-11-06-18-30-29.csv'),
    Path(r'D:\datasave\20261106_3\Project002-1_2026-11-06-16-27-52_2026-11-06-18-33-26.csv'),
]

def run(out, files):
    p = subprocess.run([str(EXE), '--generate', str(out), *map(str, files)], timeout=120)
    return p.returncode

def check(ok, message):
    if not ok:
        raise AssertionError(message)
    print('PASS:', message, flush=True)

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def main():
    check(EXE.is_file(), 'GUI executable with --generate entry point exists')
    WORK.mkdir(parents=True, exist_ok=True)
    out = WORK / 'generated'
    check(run(out, INPUTS) == 0, 'three real input files generate successfully')
    check({p.name for p in out.glob('road_*')} == EXPECTED, 'all 14 required outputs')
    before = {name: digest(out / name) for name in EXPECTED}
    check(run(out, [WORK / 'missing.csv']) != 0, 'missing input fails')
    check(before == {name: digest(out / name) for name in EXPECTED}, 'failed run preserves previous results')
    malformed = WORK / 'malformed.csv'
    malformed.write_text('header\n1,2,3\n')
    check(run(WORK / 'bad-output', [malformed]) != 0, 'short CSV row fails without crashing')
    empty = WORK / 'empty.csv'
    empty.write_text('header\n')
    check(run(WORK / 'empty-output', [empty]) != 0, 'empty track fails')
    check(run(out, [out / 'road_network.csv']) != 0, 'input/output filename collision rejected')
    check(before == {name: digest(out / name) for name in EXPECTED}, 'collision does not overwrite input')
    chinese = WORK / '中文目录'
    chinese.mkdir(exist_ok=True)
    chinese_input = chinese / '接收机.csv'
    chinese_input.write_bytes(INPUTS[0].read_bytes())
    check(run(chinese / '路网结果', [chinese_input]) == 0, 'Chinese input and output paths')
    check(all((chinese / '路网结果' / n).is_file() for n in EXPECTED), 'Chinese folder contains all outputs')
    blocked = WORK / 'blocked-output'
    blocked.mkdir(exist_ok=True)
    (blocked / 'road_network.json').mkdir(exist_ok=True)
    check(run(blocked, INPUTS) != 0, 'directory occupying output filename is rejected')
    check(not (blocked / 'road_network.csv').exists(), 'publication failure leaves no partial new result set')
    check(run(WORK / 'no-files', []) != 0, 'empty input list rejected')
    # A real Windows file lock forces publication to fail after earlier files moved.
    kernel = ctypes.WinDLL('kernel32', use_last_error=True)
    kernel.CreateFileW.argtypes = [ctypes.c_wchar_p, ctypes.c_uint32, ctypes.c_uint32,
                                  ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]
    kernel.CreateFileW.restype = ctypes.c_void_p
    kernel.CloseHandle.argtypes = [ctypes.c_void_p]
    handle = kernel.CreateFileW(str(out / 'road_edges.csv'), 0x80000000, 1, None, 3, 0, None)
    check(handle not in (None, ctypes.c_void_p(-1).value), 'test obtains exclusive deletion lock on existing result')
    try:
        check(run(out, INPUTS[:1]) != 0, 'locked result interrupts publication')
    finally:
        kernel.CloseHandle(handle)
    check(before == {name: digest(out / name) for name in EXPECTED}, 'interrupted publication restores every previous result')
    no_extra = Path(tempfile.mkdtemp(prefix='only-selected-folder-', dir=WORK))
    check(run(no_extra, INPUTS[:1]) == 0, 'fresh selected output folder succeeds')
    check(not no_extra.with_suffix('.log').exists(), 'generation does not write a log beside the selected output folder')
    reference = WORK / 'reference'
    if reference.exists():
        check(all(digest(reference / n) == before[n] for n in EXPECTED), '14 output hashes match fresh original pipeline')
    data = json.loads((out / 'road_network.json').read_text())
    check(bool(data), 'road network JSON is readable')
    original = json.loads((ROOT / 'tests' / 'original-hashes.json').read_text(encoding='utf-8-sig'))
    check(all(digest(Path(item['Path'])) == item['Hash'].lower() for item in original), 'original project files remain byte-for-byte unchanged')

if __name__ == '__main__':
    try:
        main()
    except (AssertionError, subprocess.TimeoutExpired) as ex:
        print('FAIL:', ex, file=sys.stderr)
        sys.exit(1)
