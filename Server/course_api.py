"""принимаем результаты курса по новым и прежним адресам службы"""
from typing import Literal, Annotated
from uuid import UUID
from fastapi import Depends, HTTPException
from pydantic import BaseModel, ConfigDict, Field
from db import connect
from admission import THEORY_VERSION
from practice_extended import (
    COURSE_ZONES, ALL_TOPICS, ContextError, DependencyPending,
    validate_context, calculate_course, compare_metrics,
)

class StrictModel(BaseModel):
    model_config=ConfigDict(extra="forbid",allow_inf_nan=False)

class EmergencyMetrics(StrictModel):
    entry_speed_kmh: float = Field(ge=0,le=1000,strict=True)
    peak_beta_deg: float = Field(ge=0,le=180,strict=True)
    peak_yaw_rad_s: float = Field(ge=0,le=10000,strict=True)
    max_deviation_cm: float = Field(ge=0,le=100000000,strict=True)
    peak_steering_input: float = Field(ge=0,le=1.001,strict=True)
    esc_seconds: float = Field(ge=0,le=86400,strict=True)
    abs_seconds: float = Field(ge=0,le=86400,strict=True)
    tcs_seconds: float = Field(ge=0,le=86400,strict=True)
    wet_seconds: float = Field(ge=0,le=86400,strict=True)
    rear_impulse_applied: bool = Field(strict=True)
    impulse_ns: float = Field(ge=0,le=10000000,strict=True)
    recovered: bool = Field(strict=True)
    recovery_seconds: float = Field(ge=0,le=86400,strict=True)
    lap_degrees: float = Field(ge=0,le=360.001,strict=True)
    gate_passed: bool = Field(strict=True)

class PracticeContext(StrictModel):
    version: Literal[1] = 1
    course_id: UUID | None = None
    course_step: Annotated[int,Field(ge=1,le=10,strict=True)] | None = None
    systems_off: Annotated[bool,Field(strict=True)] | None = None
    assisted_attempt_id: UUID | None = None
    metrics: EmergencyMetrics | None = None

class CourseAttempt(StrictModel):
    course_id: UUID
    attempt_ids: list[UUID] = Field(min_length=10,max_length=10)

def context_for_insert(db,student_id,payload,context):
    row=dict(payload,student_id=student_id)
    baseline=None
    if context and context["assisted_attempt_id"]:
        baseline=db.execute("""
            SELECT * FROM practice_results
            WHERE student_id=%s AND attempt_id=%s
        """,(student_id,context["assisted_attempt_id"])).fetchone()
    try:
        validate_context(row,context,baseline)
    except DependencyPending as error:
        raise HTTPException(425,{"code":"dependency_pending","message":str(error)}) from error
    except ContextError as error:
        raise HTTPException(422,{"code":"invalid_practice_context","message":str(error)}) from error

def register_course_api(app,current_user):
    def require_student(user):
        if user["role"]!="student":
            raise HTTPException(403,"Только для курсантов")
    def require_teacher(user):
        if user["role"]!="teacher" or not user["group_code"]:
            raise HTTPException(403,"Только для преподавателей")

    @app.post("/api/v1/student/course/results")
    def save_course(data:CourseAttempt,user=Depends(current_user)):
        require_student(user)
        student=user["id"]
        with connect() as db:
            def existing():
                return db.execute("""
                    SELECT c.*, ARRAY(
                        SELECT a.attempt_id FROM course_result_attempts a
                        WHERE a.student_id=c.student_id AND a.course_id=c.course_id
                        ORDER BY a.step
                    ) AS attempt_ids
                    FROM course_results c
                    WHERE c.student_id=%s AND c.course_id=%s
                """,(student,data.course_id)).fetchone()
            def duplicate(row):
                if not row or list(row["attempt_ids"])!=data.attempt_ids:
                    raise HTTPException(409,"Конфликт идентификатора зачёта")
                return dict(row,status="saved",duplicate=True)
            old=existing()
            if old:
                return duplicate(old)
            if len(set(data.attempt_ids))!=10:
                raise HTTPException(422,"Нужны десять разных попыток")
            access=db.execute("""
                SELECT COUNT(DISTINCT t.topic_id) AS n
                FROM theory_topics t
                JOIN theory_results r
                  ON r.topic_id=t.topic_id AND r.version=t.version
                WHERE t.version=%s AND t.published=TRUE
                  AND r.student_id=%s AND r.passed=TRUE AND t.topic_id=ANY(%s)
            """,(THEORY_VERSION,student,list(ALL_TOPICS))).fetchone()
            if access["n"]!=len(ALL_TOPICS):
                raise HTTPException(403,"Необходимо сдать все 12 тем")
            rows=db.execute("""
                SELECT * FROM practice_results
                WHERE student_id=%s AND attempt_id=ANY(%s)
            """,(student,data.attempt_ids)).fetchall()
            try:
                result=calculate_course(student,data.course_id,data.attempt_ids,rows)
            except DependencyPending as error:
                raise HTTPException(425,{"code":"dependency_pending","message":str(error)}) from error
            except ContextError as error:
                raise HTTPException(422,{"code":"invalid_course","message":str(error)}) from error
            saved=db.execute("""
                INSERT INTO course_results
                    (student_id,course_id,grade,penalty,completed_tasks)
                VALUES (%s,%s,%s,%s,10)
                ON CONFLICT (student_id,course_id) DO NOTHING
                RETURNING course_id
            """,(student,data.course_id,result["grade"],result["penalty"])).fetchone()
            if not saved:
                return duplicate(existing())
            for step,attempt in enumerate(data.attempt_ids,1):
                db.execute("""
                    INSERT INTO course_result_attempts(student_id,course_id,step,attempt_id)
                    VALUES (%s,%s,%s,%s)
                """,(student,data.course_id,step,attempt))
            return dict(existing(),status="saved",duplicate=False)

    @app.get("/api/v1/student/course/results")
    def own_courses(user=Depends(current_user)):
        require_student(user)
        with connect() as db:
            return db.execute("""
                SELECT c.*, ARRAY(
                    SELECT a.attempt_id FROM course_result_attempts a
                    WHERE a.student_id=c.student_id AND a.course_id=c.course_id
                    ORDER BY a.step
                ) AS attempt_ids
                FROM course_results c WHERE c.student_id=%s
                ORDER BY c.received_at DESC LIMIT 100
            """,(user["id"],)).fetchall()

    @app.get("/api/v1/teacher/course/results")
    def group_courses(user=Depends(current_user)):
        require_teacher(user)
        with connect() as db:
            return db.execute("""
                SELECT c.*,a.username,a.display_name, ARRAY(
                    SELECT x.attempt_id FROM course_result_attempts x
                    WHERE x.student_id=c.student_id AND x.course_id=c.course_id
                    ORDER BY x.step
                ) AS attempt_ids
                FROM course_results c JOIN accounts a ON a.id=c.student_id
                WHERE a.group_code=%s AND a.role='student' AND a.active=TRUE
                ORDER BY c.received_at DESC LIMIT 100
            """,(user["group_code"],)).fetchall()

    @app.get("/api/v1/teacher/emergency/comparisons")
    def comparisons(user=Depends(current_user)):
        require_teacher(user)
        with connect() as db:
            rows=db.execute("""
                SELECT o.student_id,a.username,a.display_name,o.lesson_id,o.variant,
                       b.attempt_id AS assisted_attempt_id,o.attempt_id AS off_attempt_id,
                       b.grade AS assisted_grade,o.grade AS off_grade,
                       b.penalty AS assisted_penalty,o.penalty AS off_penalty,
                       b.completed AS assisted_completed,o.completed AS off_completed,
                       b.practice_context AS assisted_context,o.practice_context AS off_context,
                       o.received_at
                FROM practice_results o
                JOIN accounts a ON a.id=o.student_id
                JOIN practice_results b
                  ON b.student_id=o.student_id
                 AND b.attempt_id::text=o.practice_context->>'assisted_attempt_id'
                WHERE a.group_code=%s AND a.role='student' AND a.active=TRUE
                  AND o.lesson_id IN (7,8,9)
                  AND o.practice_context->>'systems_off'='true'
                ORDER BY o.received_at DESC LIMIT 100
            """,(user["group_code"],)).fetchall()
        return [dict(row,comparison=compare_metrics(
            row["assisted_context"],row["off_context"],
            row["assisted_completed"] and row["off_completed"])) for row in rows]
