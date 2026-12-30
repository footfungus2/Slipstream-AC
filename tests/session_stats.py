"""Summarize the captured GPU counters. No game files or external packages needed."""
import csv
from itertools import groupby
from pathlib import Path
import sys

def intervals(path):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        rows = [{key:float(value) for key,value in row.items()} for row in csv.DictReader(stream)]
    print(path.name)
    print("Start    End   State       Scene        Real  Mid   Miss   Real/s   Submitted/s")
    groups = groupby(rows, key=lambda r:(r["state"],r["cmd"],r["sceneW"],r["sceneH"]))
    for (state,cmd,w,h),section in groups:
        records = list(section)
        if state not in (0,2,3) or not w or not h:
            continue
        # Exclude repeated samples of the final count after acs.exe begins closing.
        while len(records)>1 and records[-1]["real"]==records[-2]["real"]:
            records.pop()
        a,b=records[0],records[-1]
        elapsed=b["time"]-a["time"]
        if elapsed<1:
            continue
        real,mid,missed=[b[k]-a[k] for k in ("real","mid","drops")]
        label={0:"Off",2:"2x",3:"Auto/real"}[state]
        print(f'{a["time"]:5.2f}  {b["time"]:5.2f}   {label:10}  {w:4.0f}x{h:3.0f}   {real:5.0f} {mid:4.0f} {missed:5.0f}   {real/elapsed:6.2f}    {(real+mid)/elapsed:7.2f}')
    print(f'Largest cumulative dropped-capture count: {max(r["drops"] for r in rows):.0f}')

if __name__=="__main__":
    directory=Path(__file__).resolve().parent/"results"
    for source in ([Path(p) for p in sys.argv[1:]] or sorted(directory.glob("*.csv"))):
        intervals(source)
