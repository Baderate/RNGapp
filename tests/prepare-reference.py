"""Build a reference from copies of original sources; never run original main in-place."""
from pathlib import Path
import shutil

root = Path(__file__).resolve().parents[1]
source = Path(r'D:\VS\VSfiles\RoadNetworkGeneration')
work = root / 'tests' / 'work'
copied = work / 'reference-src'
out = work / 'reference'
copied.mkdir(parents=True, exist_ok=True)
out.mkdir(parents=True, exist_ok=True)
for p in source.iterdir():
    if p.suffix in ('.cpp', '.h'):
        shutil.copy2(p, copied / p.name)
for name in ('main.cpp', 'topology.cpp'):
    path = copied / name
    text = path.read_text(encoding='utf-8-sig')
    text = text.replace(r'D:\VS\VSfiles\RoadNetworkGeneration\output', str(out))
    path.write_text(text, encoding='utf-8-sig')
print('Reference sources copied; only output directory substituted.')
