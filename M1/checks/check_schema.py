"""Compare the v11.7 SQLite schema with the published data dictionary."""
import csv
import sqlite3
from pathlib import Path

baseline = Path(__file__).resolve().parents[1] / "baseline" / "requirements"
with sqlite3.connect(":memory:") as db:
    db.executescript((baseline / "08_SQLite_Schema.sql").read_text(encoding="utf-8-sig"))
    tables = [r[0] for r in db.execute("SELECT name FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%'")]
    fields = {(t, r[1]) for t in tables for r in db.execute(f'PRAGMA table_info("{t}")')}
    with (baseline / "07_SQLite_Data_Dictionary.csv").open(encoding="utf-8-sig", newline="") as stream:
        documented = {(r["Table"], r["Column"]) for r in csv.DictReader(stream)}
    if fields != documented:
        raise SystemExit(f"Differences: {fields ^ documented}")
    print(f"{len(tables)} application tables, {len(fields)} documented fields matched")
