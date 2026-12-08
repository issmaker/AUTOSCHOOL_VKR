"""здесь администратор выбирает группу и создаёт учётную запись"""

import re
from uuid import uuid4

from fastapi import Depends, HTTPException, Request
from psycopg.errors import ForeignKeyViolation

from db import connect


def valid_password(password):
    # ограничение по байтам нужно чтобы проверка работала и со старым хешем
    return (
        8 <= len(password) <= 72
        and password.isprintable()
        and bool(password.strip())
        and len(password.encode("utf-8")) <= 72
    )


async def read_account(request: Request):
    # возвращаем свои сообщения чтобы пароль не попал в текст ошибки
    try:
        account = await request.json()
    except ValueError:
        raise HTTPException(422, "Не удалось прочитать данные пользователя") from None

    fields = {"username", "display_name", "password", "role", "group_code"}
    if not isinstance(account, dict) or account.keys() != fields:
        raise HTTPException(422, "Заполни все поля")
    if not all(isinstance(value, str) for value in account.values()):
        raise HTTPException(422, "Поля пользователя должны быть текстом")

    username = account["username"].strip()
    if not re.fullmatch(r"[a-zA-Z0-9_.-]{1,64}", username):
        raise HTTPException(422, "Логин должен содержать латинские буквы, цифры или знаки . _ -")
    account["username"] = username.lower()

    name = account["display_name"].strip()
    if not 1 <= len(name) <= 120 or not name.isprintable():
        raise HTTPException(422, "Укажи имя длиной до 120 символов")
    account["display_name"] = name

    if not valid_password(account["password"]):
        raise HTTPException(422, "Пароль должен содержать от 8 символов и занимать до 72 байт")
    if account["role"] not in ("teacher", "student"):
        raise HTTPException(422, "Можно добавить преподавателя или курсанта")
    group_code = account["group_code"]
    if not 1 <= len(group_code) <= 128 or not group_code.isprintable():
        raise HTTPException(422, "Выбери группу")
    return account


def register_admin_api(app, current_user, hash_password):
    def require_admin(user=Depends(current_user)):
        # роль берём из текущей учётной записи на сервере
        if user["role"] != "admin":
            raise HTTPException(403, "Эта операция доступна администратору")

    @app.get("/api/v1/admin/groups")
    def admin_groups(_admin=Depends(require_admin)):
        with connect() as db:
            groups = db.execute("SELECT code, name FROM school_groups ORDER BY code").fetchall()
        return {"groups": groups}

    @app.post("/api/v1/admin/users", status_code=201)
    def admin_create_user(_admin=Depends(require_admin), account=Depends(read_account)):
        username = account["username"]
        group_code = account["group_code"]
        password_hash = hash_password(account["password"])

        with connect() as db:
            group = db.execute(
                "SELECT code FROM school_groups WHERE code = %s", (group_code,)
            ).fetchone()
            if group is None:
                raise HTTPException(422, "Указанная группа не найдена")

            # учитываем старые логины с заглавными буквами
            existing = db.execute(
                "SELECT id FROM accounts WHERE lower(username) = %s", (username,)
            ).fetchone()
            if existing is not None:
                raise HTTPException(409, "Этот логин уже занят")

            # при двух одинаковых запросах база добавит только одну запись
            try:
                saved = db.execute(
                    """
                    INSERT INTO accounts (id, username, display_name, password_hash, role, group_code, active)
                    VALUES (%s, %s, %s, %s, %s, %s, TRUE)
                    ON CONFLICT DO NOTHING
                    RETURNING id, username, display_name, role, group_code
                    """,
                    (uuid4(), username, account["display_name"], password_hash, account["role"], group_code),
                ).fetchone()
            except ForeignKeyViolation:
                raise HTTPException(422, "Указанная группа не найдена") from None
            if saved is None:
                raise HTTPException(409, "Этот логин уже занят")
        return saved
