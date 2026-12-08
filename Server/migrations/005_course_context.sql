ALTER TABLE practice_results ADD COLUMN practice_context JSONB
    CHECK (practice_context IS NULL OR jsonb_typeof(practice_context)='object');

CREATE UNIQUE INDEX practice_course_completed_step_idx
    ON practice_results(student_id,
       (practice_context->>'course_id'),(practice_context->>'course_step'))
    WHERE completed AND practice_context->>'course_id' IS NOT NULL;

CREATE TABLE course_results (
    student_id UUID NOT NULL REFERENCES accounts(id),
    course_id UUID NOT NULL,
    grade INTEGER NOT NULL CHECK (grade BETWEEN 2 AND 5),
    penalty INTEGER NOT NULL CHECK (penalty>=0),
    completed_tasks INTEGER NOT NULL CHECK (completed_tasks=10),
    received_at TIMESTAMPTZ NOT NULL DEFAULT NOW(),
    PRIMARY KEY(student_id,course_id)
);

CREATE TABLE course_result_attempts (
    student_id UUID NOT NULL,
    course_id UUID NOT NULL,
    step SMALLINT NOT NULL CHECK(step BETWEEN 1 AND 10),
    attempt_id UUID NOT NULL,
    PRIMARY KEY(student_id,course_id,step),
    UNIQUE(student_id,attempt_id),
    FOREIGN KEY(student_id,course_id) REFERENCES course_results(student_id,course_id) ON DELETE CASCADE,
    FOREIGN KEY(student_id,attempt_id) REFERENCES practice_results(student_id,attempt_id)
);
CREATE INDEX course_student_date_idx ON course_results(student_id,received_at DESC);
