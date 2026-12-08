from pathlib import Path
from db import connect
with connect() as db:
    db.execute("SELECT pg_advisory_xact_lock(20261201)")
    previous=db.execute("SELECT version FROM schema_migrations WHERE version=4").fetchone()
    if not previous:
        raise RuntimeError("Migration 004 required")
    if not db.execute("SELECT version FROM schema_migrations WHERE version=5").fetchone():
        db.execute((Path(__file__).resolve().parent/"migrations/005_course_context.sql").read_text(encoding="utf-8"))
        db.execute("INSERT INTO schema_migrations(version) VALUES(5)")
    db.execute("SELECT practice_context FROM practice_results LIMIT 0")
    db.execute("SELECT course_id FROM course_results LIMIT 0")
    db.execute("SELECT step FROM course_result_attempts LIMIT 0")
print("Migration 005: OK")
