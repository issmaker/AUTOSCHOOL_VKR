-- для старых результатов сохраняем отметку о том, что сервер ещё не проверял оценку
-- версия один означает, что сервер проверил допуск, события и оценку
ALTER TABLE practice_results
    ADD COLUMN grading_version SMALLINT NOT NULL DEFAULT 0
        CHECK (grading_version >= 0);
