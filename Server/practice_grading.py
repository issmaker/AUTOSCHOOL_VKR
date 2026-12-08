"""проверяем штрафы и оценку по событиям, которые прислала игра
"""
from math import isfinite

GRADING_VERSION = 1

# указываем номера уроков из игры и число штрафных баллов
ALL = frozenset(range(2, 12))
PARKING = frozenset((2, 3))
ROUTE = frozenset((4, 5, 6))
EMERGENCY = frozenset((7, 8, 9))
ROAD = frozenset((10, 11))

RULES = {
    "belt": (ALL, 10),
    "light": (ALL, 5),
    "handbrake": (ALL, 5),
    "engine_off_moving": (ALL, 5),
    "grass": (ALL, 10),
    "departure_signal": (ALL, 5),
    "solid_line": (ALL, 15),
    "junction_reverse": (ALL, 15),
    "junction_signal": (ALL, 5),
    "junction_signal_late": (ALL, 3),
    "impact": (ALL, 15),
    "parking_speed": (PARKING, 5),
    "early_reverse": (PARKING, 5),
    "reverse_retries": (PARKING, 15),
    "parking_signal": (PARKING, 5),
    "parking_boundary": (PARKING, 15),
    "parking_side": (frozenset((2,)), 5),
    "route_boundary": (ROUTE, 10),
    "route_reverse": (frozenset((5, 6)), 5),
    "route_speed": (ROUTE, 5),
    "hill_missed": (frozenset((4,)), 15),
    "hill_rollback": (frozenset((4,)), 15),
    "bump_speed": (frozenset((5,)), 5),
    "route_missed_gate": (frozenset((5, 6)), 10),
    "cone_contact": (frozenset((6,)), 10),
    "cone_side": (frozenset((6,)), 10),
    "emergency_speed": (EMERGENCY, 5),
    "emergency_loss": (EMERGENCY, 15),
    "avoid_entry": (frozenset((7,)), 5),
    "avoid_contact": (frozenset((7,)), 15),
    "avoid_gate": (frozenset((7,)), 10),
    "avoid_return": (frozenset((7,)), 10),
    "kick_speed": (frozenset((8,)), 5),
    "kick_missed": (frozenset((8,)), 10),
    "straight_deviation": (frozenset((8,)), 10),
    "circle_line": (frozenset((9,)), 10),
    "circle_reverse": (frozenset((9,)), 5),
    "road_speed": (ROAD, 5),
    "red_signal": (frozenset((10,)), 15),
    "pedestrian_yield": (frozenset((11,)), 15),
}

class GradingError(ValueError):
    pass


def grade_for(completed, penalty):
    """используем ту же шкалу оценок, что и в игре"""
    if not completed:
        return 1
    if penalty == 0:
        return 5
    if penalty <= 10:
        return 4
    if penalty <= 25:
        return 3
    return 2


def verify_result(data):
    """проверяем порядок событий, штрафы и итоговую оценку, а для повторной отправки сохраняем исходные данные попытки
    """
    lesson = data["lesson_id"]
    duration = data["duration_s"]
    if lesson not in ALL or not isfinite(duration) or duration < 0:
        raise GradingError("Недопустимый урок или продолжительность")
    penalty = 0
    side_crossings = 0
    previous_time = 0.0
    for index, event in enumerate(data["errors"], 1):
        code = event["code"].casefold()
        rule = RULES.get(code)
        if rule is None:
            raise GradingError(f"Ошибка {index}: неизвестный код {code}")
        zones, points = rule
        if lesson not in zones:
            raise GradingError(f"Ошибка {index}: код не относится к этому уроку")
        if code == "early_reverse" and data["mode"] != "training":
            raise GradingError("early_reverse допустим только в обучении")
        if code == "parking_side":
            side_crossings += 1
            points = 5 if side_crossings == 1 else 15
        if event["points"] != points:
            raise GradingError(f"Ошибка {index}: неверный вес штрафа ({code})")
        time_s = event["time_s"]
        if not isfinite(time_s) or time_s < 0 or time_s > duration + 0.001:
            raise GradingError(f"Ошибка {index}: время вне попытки")
        if time_s + 0.001 < previous_time:
            raise GradingError(f"Ошибка {index}: нарушен порядок событий")
        previous_time = max(previous_time, time_s)
        penalty += points
    grade = grade_for(data["completed"], penalty)
    if data["penalty"] != penalty:
        raise GradingError(f"Штраф не совпадает с журналом: ожидается {penalty}")
    if data["grade"] != grade:
        raise GradingError(f"Оценка не совпадает с расчётом: ожидается {grade}")
    return penalty, grade


def unit_tests():
    from copy import deepcopy

    count = 0

    def check(label, condition):
        nonlocal count
        if not condition:
            raise AssertionError(label)
        count += 1

    def payload(lesson=3, events=(), completed=True, mode="practice"):
        events = [
            {"code": code, "points": points, "time_s": float(i + 1), "message": code}
            for i, (code, points) in enumerate(events)
        ]
        penalty = sum(e["points"] for e in events)
        return {
            "lesson_id": lesson, "mode": mode, "duration_s": 100.0,
            "completed": completed, "penalty": penalty,
            "grade": grade_for(completed, penalty), "errors": events,
        }

    def rejects(label, data):
        try:
            verify_result(data)
        except GradingError:
            check(label, True)
        else:
            check(label, False)

    for p, expected in ((0,5),(1,4),(10,4),(11,3),(25,3),(26,2),(100000,2)):
        check(f"grade {p}", grade_for(True,p)==expected)
        check(f"incomplete {p}", grade_for(False,p)==1)
    # проверяем все сорок видов ошибок и учитываем, что регистр букв в их названиях не важен
    for code,(zones,points) in RULES.items():
        data=payload(min(zones),[(code.upper(),points)],
                     mode="training" if code=="early_reverse" else "practice")
        check(code,verify_result(data)==(points,grade_for(True,points)))
    check("zero penalties",verify_result(payload())==(0,5))
    check("incomplete",verify_result(payload(events=[("belt",10)],completed=False))==(10,1))
    check("parking side escalation",verify_result(payload(2,[("parking_side",5),("parking_side",15),("parking_side",15)]))==(35,2))
    check("all grade boundaries",
          verify_result(payload(3,[("belt",10),("light",5),("belt",10)]))==(25,3))
    data=payload(3,[("belt",10)])
    for field,value in (("penalty",0),("grade",5),("duration_s",0.5)):
        changed=deepcopy(data); changed[field]=value
        rejects("tampered "+field,changed)
    changed=deepcopy(data); changed["errors"][0]["points"]=1
    rejects("tampered points",changed)
    changed=deepcopy(data); changed["errors"][0]["code"]="unknown"
    rejects("unknown code",changed)
    rejects("wrong lesson",payload(3,[("kick_speed",5)]))
    rejects("wrong mode",payload(3,[("early_reverse",5)]))
    rejects("wrong escalation",payload(2,[("parking_side",5),("parking_side",5)]))
    changed=payload(3,[("belt",10),("light",5)])
    changed["errors"][1]["time_s"]=0.5
    rejects("out of order",changed)
    changed=deepcopy(data); changed["errors"][0]["time_s"]=float("nan")
    rejects("nonfinite event",changed)
    return count


if __name__ == "__main__":
    print(f"GRADING UNIT TESTS: {unit_tests()} PASS")
