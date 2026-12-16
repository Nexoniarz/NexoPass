"""Rebuild the offline index from a public HIBP /api/v3/breaches JSON download."""
import datetime
import json
from pathlib import Path
import re
import sys

reports = json.loads(Path(sys.argv[1]).read_text(encoding="utf-8"))
latest = {}
for report in reports:
    domain = (report["Domain"] or "").strip().lower()
    if not report["IsVerified"] or "Passwords" not in report["DataClasses"]:
        continue
    if any(report.get(k) for k in ("IsSpamList", "IsFabricated", "IsRetired", "IsMalware", "IsStealerLog")):
        continue
    if not re.fullmatch(r"[a-z0-9-]+(?:\.[a-z0-9-]+)+", domain):
        continue
    date = datetime.date.fromisoformat(report["BreachDate"])
    latest[domain] = max(date, latest.get(domain, date))
if not latest:
    raise ValueError("No matching reports")
stamp = max(datetime.date.fromisoformat(r["ModifiedDate"][:10]) for r in reports)
out = Path(__file__).resolve().parents[1] / "shared/resources/breaches.tsv"
out.write_text(f"{stamp}\n" + "".join(f"{d}\t{latest[d]}\n" for d in sorted(latest)), encoding="utf-8")
print(f"{len(latest)} domains, latest catalogue change {stamp}")
