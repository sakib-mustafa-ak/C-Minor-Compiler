"""Check the C17 traceability ledger inventory and optionally compare with the local SRS."""

import argparse
from collections import Counter
import csv
from pathlib import Path
import re

C_ROOT = Path(__file__).resolve().parents[1]
REQUIRED = (
    "Requirement ID", "Requirement summary", "Implementation file", "Implementation reference",
    "Test or inspection ID", "Expected result", "Observed result", "Status", "Evidence path",
    "Reproduction",
)
STATUSES = {"PASS", "REVIEW_REQUIRED", "FAIL", "NOT_STARTED", "IMPLEMENTED_UNVERIFIED"}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--srs", type=Path)
    options = parser.parse_args()
    ledger = C_ROOT / "docs/TRACEABILITY.csv"
    with ledger.open(newline="", encoding="utf-8") as stream:
        records = list(csv.DictReader(stream))
    ids = Counter(row["Requirement ID"] for row in records)
    if len(ids) != 98 or set(ids.values()) != {1}:
        raise SystemExit(f"expected 98 unique requirement IDs, found {len(ids)}")
    if options.srs is not None:
        expected = Counter(re.findall(
            r"^([A-Z]+(?:-[A-Z]+)*-\d{3})\s+COMPULSORY\b",
            options.srs.read_text(encoding="utf-8"), flags=re.M,
        ))
        if ids != expected:
            raise SystemExit(f"SRS mismatch: missing {expected - ids}, additional {ids - expected}")
        print("Local SRS comparison: 98 compulsory IDs, exact match")
    for row in records:
        if any(not row.get(field, "").strip() for field in REQUIRED) or row["Status"] not in STATUSES:
            raise SystemExit(f"incomplete record: {row['Requirement ID']}")
        if row["Status"] != "PASS" and not row.get("Outstanding issue", "").strip():
            raise SystemExit(f"open issue is missing: {row['Requirement ID']}")
        for name in row["Evidence path"].split("; "):
            if not (C_ROOT / name).is_file():
                raise SystemExit(f"{row['Requirement ID']}: evidence absent: {name}")
    print(dict(sorted(Counter(row["Status"] for row in records).items())))


if __name__ == "__main__":
    main()
