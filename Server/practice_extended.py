"""проверяем результаты упражнений и всего курса по показателям, которые прислала игра
"""
from math import isfinite
from uuid import UUID

COURSE_ZONES = (2, 3, 10, 11, 4, 5, 6, 8, 9, 7)
EMERGENCY_ZONES = (7, 8, 9)
ALL_TOPICS = tuple(range(2, 12)) + (13, 14)
METRIC_LIMITS = {
    "entry_speed_kmh": 1000, "peak_beta_deg": 180,
    "peak_yaw_rad_s": 10000, "max_deviation_cm": 100000000,
    "peak_steering_input": 1.001, "esc_seconds": 86400,
    "abs_seconds": 86400, "tcs_seconds": 86400,
    "wet_seconds": 86400, "impulse_ns": 10000000,
    "recovery_seconds": 86400, "lap_degrees": 360.001,
}
FLAG_FIELDS = ("rear_impulse_applied", "recovered", "gate_passed")


class ContextError(ValueError):
    pass


class DependencyPending(ContextError):
    pass


def fail(message):
    raise ContextError(message)


def validate_context(row, context, baseline=None):
    if context is None:
        return
    zone, mode = row["lesson_id"], row["mode"]
    course, step = context["course_id"], context["course_step"]
    off, assisted, metrics = (context["systems_off"],
                              context["assisted_attempt_id"],
                              context["metrics"])
    if context["version"] != 1:
        fail("Unsupported practice context version")
    if (course is None) != (step is None):
        fail("course_id and course_step must be supplied together")
    if course is not None:
        if not 1 <= step <= 10 or COURSE_ZONES[step-1] != zone:
            fail("Invalid course lesson or step")
        if mode != "practice" or row["variant"] != 1:
            fail("Course requires independent practice, variant 1")
    if zone not in EMERGENCY_ZONES:
        if any(v is not None for v in (off, assisted, metrics)):
            fail("Emergency metrics do not belong to this lesson")
        if course is None:
            fail("Empty context")
        return
    if type(off) is not bool or not isinstance(metrics, dict):
        fail("Emergency context requires systems_off and metrics")
    if set(metrics) != set(METRIC_LIMITS) | set(FLAG_FIELDS):
        fail("Incomplete or unexpected emergency metrics")
    for key, limit in METRIC_LIMITS.items():
        v = metrics[key]
        if type(v) not in (int,float) or not isfinite(v) or not 0 <= v <= limit:
            fail("Invalid metric: " + key)
    for key in FLAG_FIELDS:
        if type(metrics[key]) is not bool:
            fail("Invalid metric: " + key)
    for key in ("esc_seconds","abs_seconds","tcs_seconds","wet_seconds","recovery_seconds"):
        if metrics[key] > row["duration_s"] + 0.1:
            fail("Metric exceeds duration: " + key)
    if metrics["rear_impulse_applied"] != (metrics["impulse_ns"] > 0):
        fail("Inconsistent rear impulse")
    if metrics["recovered"] and not metrics["rear_impulse_applied"]:
        fail("Recovery without rear impulse")
    if not metrics["recovered"] and metrics["recovery_seconds"] != 0:
        fail("Recovery time without recovery")
    if zone != 8 and (metrics["rear_impulse_applied"] or metrics["recovered"]):
        fail("Rear impulse belongs to wet straight only")
    if zone != 9 and metrics["lap_degrees"] != 0:
        fail("Lap angle belongs to wet circle only")
    if zone != 7 and metrics["gate_passed"]:
        fail("Obstacle gate belongs to avoidance only")
    if row["completed"]:
        if zone == 7 and not metrics["gate_passed"]:
            fail("Completed avoidance requires a passed gate")
        if zone == 8 and not metrics["recovered"]:
            fail("Completed wet straight requires recovery")
        if zone == 9 and (metrics["lap_degrees"] < 355 or metrics["wet_seconds"] <= 5):
            fail("Completed wet circle requires lap and wet contact")
    if not off:
        if assisted is not None:
            fail("Assisted run cannot reference another assisted run")
        return
    if mode != "practice" or course is not None or not assisted:
        fail("Systems-off run requires a standalone practice baseline")
    if any(metrics[k] > 0.01 for k in ("esc_seconds","abs_seconds","tcs_seconds")):
        fail("Electronic assistants active in systems-off run")
    if str(row["attempt_id"]) == assisted:
        fail("An attempt cannot reference itself")
    if baseline is None:
        raise DependencyPending("Assisted practice has not been saved yet")
    c = baseline.get("practice_context") or {}
    if (str(baseline["student_id"]) != str(row["student_id"])
            or str(baseline["attempt_id"]) != assisted
            or baseline["lesson_id"] != zone
            or baseline["variant"] != row["variant"]
            or baseline["mode"] != "practice" or not baseline["completed"]
            or baseline["grading_version"] < 1
            or c.get("systems_off") is not False
            or c.get("course_id") is not None
            or not isinstance(c.get("metrics"), dict)):
        fail("Incompatible assisted practice")


def calculate_course(student_id, course_id, attempt_ids, rows):
    """учитываем только завершённые самостоятельные попытки этого прохождения в исходном порядке"""
    ids = [str(x) for x in attempt_ids]
    if len(ids) != 10 or len(set(ids)) != 10:
        fail("Ten unique attempt IDs required")
    indexed = {str(r["attempt_id"]): r for r in rows}
    if not set(ids) <= set(indexed):
        raise DependencyPending("Some course attempts have not been saved yet")
    grades = []
    penalty = 0
    for step, attempt in enumerate(ids, 1):
        row = indexed[attempt]
        c = row.get("practice_context") or {}
        if (str(row["student_id"]) != str(student_id)
                or row["lesson_id"] != COURSE_ZONES[step-1]
                or row["variant"] != 1 or row["mode"] != "practice"
                or not row["completed"] or row["grading_version"] < 1
                or c.get("course_id") != str(course_id)
                or c.get("course_step") != step or c.get("systems_off") is True):
            fail("Invalid course attempt at step " + str(step))
        grade, points = row["grade"], row["penalty"]
        expected = 5 if points == 0 else 4 if points <= 10 else 3 if points <= 25 else 2
        if type(points) is not int or points < 0 or grade != expected:
            fail("Invalid stored grading at step " + str(step))
        grades.append(grade)
        penalty += points
    # округляем положительную половину вверх, как в игре
    return {"grade": (sum(grades)+5)//10, "penalty": penalty, "completed_tasks": 10}


def compare_metrics(on, off, completed=True):
    a,b = on["metrics"],off["metrics"]
    gap = abs(b["entry_speed_kmh"]-a["entry_speed_kmh"])
    return {
        "entry_speed_gap_kmh": round(gap, 3),
        "entry_speed_comparable": bool(completed and a["entry_speed_kmh"]>0
                                        and b["entry_speed_kmh"]>0 and gap<=3),
        "delta_peak_beta_deg": round(b["peak_beta_deg"]-a["peak_beta_deg"],3),
        "delta_peak_yaw_rad_s": round(b["peak_yaw_rad_s"]-a["peak_yaw_rad_s"],4),
        "delta_max_deviation_cm": round(b["max_deviation_cm"]-a["max_deviation_cm"],3),
        "delta_recovery_seconds": round(b["recovery_seconds"]-a["recovery_seconds"],3)
            if a["recovered"] and b["recovered"] else None,
    }


def unit_tests():
    from copy import deepcopy
    from uuid import uuid4
    n = 0
    def check(value):
        nonlocal n
        assert value
        n+=1
    def reject(fn, cls=ContextError):
        try: fn()
        except cls: check(True)
        else: raise AssertionError("Invalid input accepted")
    student,course=str(uuid4()),str(uuid4())
    def row(zone=8,points=0):
        return dict(student_id=student,attempt_id=str(uuid4()),lesson_id=zone,
            variant=1,mode="practice",completed=True,duration_s=40.0,
            grading_version=1,grade=5 if not points else 4,penalty=points)
    def context(zone=8,off=False,baseline=None,run=None,step=None):
        m={k:0.0 for k in METRIC_LIMITS}
        m.update({k:False for k in FLAG_FIELDS})
        m["entry_speed_kmh"]=45.0
        if zone==8:
            m.update(rear_impulse_applied=True,impulse_ns=2062.5,
                     recovered=True,recovery_seconds=2.5)
        if zone==7:
            m["gate_passed"]=True
        if zone==9:
            m.update(lap_degrees=355.2,wet_seconds=10.0)
        return dict(version=1,course_id=run,course_step=step,
                    systems_off=off if zone in EMERGENCY_ZONES else None,
                    assisted_attempt_id=baseline,metrics=m if zone in EMERGENCY_ZONES else None)
    a=row(); c=context(); validate_context(a,c); check(True)
    a["practice_context"]=c
    b=row(); d=context(off=True,baseline=a["attempt_id"])
    validate_context(b,d,a); check(True)
    reject(lambda:validate_context(b,d),DependencyPending)
    for field,value in (("student_id",str(uuid4())),("lesson_id",7),("variant",2),
                        ("mode","training"),("completed",False),("grading_version",0)):
        x=dict(a,**{field:value}); reject(lambda:validate_context(b,d,x))
    for field,value in (("entry_speed_kmh",float("nan")),("peak_beta_deg",181),
                        ("esc_seconds",1),("wet_seconds",41),("lap_degrees",20),
                        ("impulse_ns",0),("gate_passed",True)):
        x=deepcopy(d);x["metrics"][field]=value
        reject(lambda:validate_context(b,x,a))
    reject(lambda:validate_context(dict(b,mode="training"),d,a))
    for z,k,v in ((7,"gate_passed",False),(8,"recovered",False),(9,"lap_degrees",354),(9,"wet_seconds",5)):
        x=context(z); x["metrics"][k]=v
        if z==8: x["metrics"]["recovery_seconds"]=0
        reject(lambda:validate_context(row(z),x))
    reject(lambda:validate_context(row(3),c))
    reject(lambda:validate_context(row(3),context(3,run=course,step=1)))
    reject(lambda:validate_context(row(3),context(3,run=course)))
    rows=[]
    for i,z in enumerate(COURSE_ZONES,1):
        r=row(z,10 if i<=5 else 0)
        ctx=context(z,run=course,step=i)
        validate_context(r,ctx)
        r["practice_context"]=ctx
        rows.append(r);check(True)
    ids=[r["attempt_id"] for r in rows]
    check(calculate_course(student,course,ids,rows)==dict(grade=5,penalty=50,completed_tasks=10))
    reject(lambda:calculate_course(student,course,ids,rows[:-1]),DependencyPending)
    reject(lambda:calculate_course(student,course,ids[:-1]+[ids[0]],rows))
    reject(lambda:calculate_course(student,course,list(reversed(ids)),rows))
    reject(lambda:calculate_course(student,str(uuid4()),ids,rows))
    x=deepcopy(rows);x[0]["completed"]=False
    reject(lambda:calculate_course(student,course,ids,x))
    check(compare_metrics(c,d)["entry_speed_comparable"])
    d["metrics"]["entry_speed_kmh"]=50
    check(not compare_metrics(c,d)["entry_speed_comparable"])
    check(not compare_metrics(c,c,False)["entry_speed_comparable"])
    d["metrics"]["recovered"]=False
    check(compare_metrics(c,d)["delta_recovery_seconds"] is None)
    return n
