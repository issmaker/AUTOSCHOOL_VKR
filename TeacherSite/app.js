"use strict";

const lessons = {
  1: "Свободное вождение",
  2: "Параллельная парковка",
  3: "Парковка под 90°",
  4: "Эстакада",
  5: "Неровности",
  6: "Змейка",
  7: "Контраварийный объезд",
  8: "Мокрая прямая",
  9: "Мокрый круг",
  10: "Перекрёсток",
  11: "Пешеходный переход",
  12: "Комплексный зачёт",
  13: "Дорожные знаки",
  14: "Дорожные ситуации"
};

const stages = {
  theory: "Теория",
  training: "Обучение",
  practice: "Практика",
  course: "Зачёт"
};

// придуманные записи для просмотра страницы без сервера
const demoData = {
  overview: { student_count: 3, theory_attempts: 2, practice_attempts: 3 },
  theory: [
    { display_name: "Анна Петрова", topic_id: 2, score: 5, passed: true, received_at: "2026-12-06T09:30:00" },
    { display_name: "Мария Соколова", topic_id: 13, score: 3, passed: false, received_at: "2026-12-06T11:10:00",
      feedback: [{ question_no: 2, correct: false, explanation: "Перед знаком СТОП требуется остановка" }] }
  ],
  practice: [
    { display_name: "Анна Петрова", lesson_id: 2, mode: "training", completed: true, grade: 4, penalty: 2,
      received_at: "2026-12-06T10:12:00", errors: [{ message: "Движение без указателя поворота", points: 2 }] },
    { display_name: "Анна Петрова", lesson_id: 2, mode: "practice", completed: true, grade: 5, penalty: 0,
      received_at: "2026-12-06T10:45:00" },
    { display_name: "Иван Орлов", lesson_id: 4, mode: "practice", completed: true, grade: 3, penalty: 5,
      received_at: "2026-12-06T11:42:00", errors: [{ message: "Откат на подъёме", points: 5 }] }
  ],
  courses: [
    { display_name: "Иван Орлов", grade: 4, penalty: 5, completed_tasks: 10, received_at: "2026-12-06T12:05:00" }
  ]
};

const localPage = location.protocol === "file:" ||
  ["localhost", "127.0.0.1", "::1", "[::1]"].includes(location.hostname);

// ключ входа живёт только пока открыта страница
let token = "";
let session = 0;
let demoMode = false;
let results = [];

function element(id) {
  return document.getElementById(id);
}

function message(id, text, isError = false) {
  const notice = element(id);
  notice.textContent = text;
  notice.hidden = !text;
  notice.classList.toggle("is-error", isError);
}

// все запросы идут на сервер с тем же адресом что и страница
async function request(path, method = "GET", data = null, key = token) {
  const headers = { Accept: "application/json" };
  const options = { method, headers, cache: "no-store" };

  if (key) headers.Authorization = "Bearer " + key;
  if (data !== null) {
    headers["Content-Type"] = "application/json";
    options.body = JSON.stringify(data);
  }

  const controller = new AbortController();
  options.signal = controller.signal;
  const timer = setTimeout(() => controller.abort(), 15000);

  try {
    const response = await fetch("/api/v1" + path, options);
    if (!response.ok) {
      const error = new Error("Ошибка запроса");
      error.status = response.status;
      if (response.status === 422) {
        const body = await response.json().catch(() => null);
        if (typeof body?.detail === "string") error.detail = body.detail;
      }
      throw error;
    }
    if (response.status === 204) return null;
    return await response.json();
  } finally {
    clearTimeout(timer);
  }
}

function errorText(error) {
  if (error.status === 401) return "Сессия истекла. Войдите снова.";
  if (error.status === 403) return "У этой учётной записи нет доступа к разделу.";
  if (error.status === 429) return "Слишком много попыток. Попробуйте позже.";
  if (error.name === "AbortError") return "Сервер долго отвечает. Попробуйте ещё раз.";
  return "Не удалось получить данные. Проверьте соединение и попробуйте ещё раз.";
}

function readList(data) {
  if (Array.isArray(data)) return data;
  if (data && Array.isArray(data.results)) return data.results;
  throw new Error("Сервер вернул неизвестный формат");
}

function formatDate(value) {
  if (!value) return "—";
  const date = new Date(value);
  if (Number.isNaN(date.getTime())) return "—";
  return date.toLocaleString("ru-RU", {
    day: "numeric", month: "short", year: "numeric", hour: "2-digit", minute: "2-digit"
  });
}

// у теории и заездов разные поля поэтому собираем из них одинаковые строки
function makeRow(record, stage, lessonId) {
  return {
    student: record.display_name || record.username || "Курсант",
    username: record.username || "",
    lessonId: String(lessonId),
    lesson: record.title || lessons[lessonId] || "Урок " + lessonId,
    stage,
    grade: stage === "theory" ? record.score : record.grade,
    passed: record.passed,
    completed: record.completed !== false,
    penalty: stage === "theory" ? null : record.penalty,
    date: record.received_at,
    details: []
  };
}

function prepareResults(data) {
  const rows = [];

  // для теории берём оценку и ответы на вопросы
  for (const record of data.theory) {
    const row = makeRow(record, "theory", record.topic_id);
    const feedback = Array.isArray(record.feedback) ? record.feedback : [];
    for (const answer of feedback) {
      const outcome = answer.correct ? "верно" : "ошибка";
      row.details.push("Вопрос " + answer.question_no + " · " + outcome +
        (answer.explanation ? " · " + answer.explanation : ""));
    }
    rows.push(row);
  }

  // для заезда берём оценку время и штрафы
  for (const record of data.practice) {
    const stage = record.mode === "training" ? "training" : "practice";
    const row = makeRow(record, stage, record.lesson_id);
    if (Number(record.variant) > 1) row.details.push("Вариант " + record.variant);
    if (record.duration_s != null) row.details.push("Время · " + record.duration_s + " с");
    const errors = Array.isArray(record.errors) ? record.errors : [];
    for (const error of errors) {
      let text = error.message || error.code || "Нарушение";
      if (error.points != null) text += " · " + error.points + " б.";
      if (error.time_s != null) text += " · " + error.time_s + " с";
      row.details.push(text);
    }
    rows.push(row);
  }

  for (const record of data.courses) {
    const row = makeRow(record, "course", 12);
    if (record.completed_tasks != null) row.details.push("Выполнено заданий · " + record.completed_tasks + " из 10");
    rows.push(row);
  }

  // новые попытки ставим выше старых
  rows.sort((a, b) => (Date.parse(b.date) || 0) - (Date.parse(a.date) || 0));
  return rows;
}

// в фильтр попадают занятия по которым уже есть оценки
function fillLessons() {
  const select = element("lesson-filter");
  const previous = select.value;
  const lessonNames = {};
  for (const row of results) {
    lessonNames[row.lessonId] = lessons[row.lessonId] || row.lesson;
  }
  const ids = Object.keys(lessonNames).sort((a, b) => Number(a) - Number(b));

  select.replaceChildren(new Option("Все занятия", ""));
  for (const id of ids) select.add(new Option(lessonNames[id], id));
  if (ids.includes(previous)) select.value = previous;
}

function addCell(row, value) {
  const cell = row.insertCell();
  cell.textContent = value == null ? "—" : value;
  return cell;
}

function showGrade(cell, row) {
  const badge = document.createElement("span");
  let tone = "is-neutral";
  badge.textContent = row.grade == null ? "—" : row.grade;

  if (!row.completed) {
    badge.textContent = row.grade == null ? "Не завершено" : row.grade + " · Не завершено";
  } else if (row.grade != null) {
    if (row.stage === "theory" || row.stage === "course") badge.textContent += " / 5";
    if (row.stage === "theory" && typeof row.passed === "boolean") {
      badge.textContent += row.passed ? " · Сдано" : " · Не сдано";
      tone = row.passed ? "is-good" : "is-bad";
    } else if (Number(row.grade) >= 4) tone = "is-good";
    else if (Number(row.grade) >= 3) tone = "is-warn";
    else tone = "is-bad";
  }

  badge.className = "result-badge " + tone;
  cell.append(badge);
}

function showDetails(cell, notes) {
  if (notes.length === 0) {
    cell.textContent = "—";
    return;
  }

  const details = document.createElement("details");
  details.className = "row-details";
  const summary = document.createElement("summary");
  summary.className = "table-action";
  summary.textContent = "Подробнее";
  const list = document.createElement("ul");
  list.className = "details-list";

  for (const note of notes) {
    const item = document.createElement("li");
    item.textContent = note;
    list.append(item);
  }

  details.append(summary, list);
  cell.append(details);
}

// при каждом изменении фильтра заново рисуем только подходящие записи
function renderResults() {
  const search = element("student-filter").value.trim().toLocaleLowerCase("ru");
  const lesson = element("lesson-filter").value;
  const stage = element("stage-filter").value;
  const body = element("results-body");
  let shown = 0;
  body.replaceChildren();

  for (const result of results) {
    const student = (result.student + " " + result.username).toLocaleLowerCase("ru");
    if (search && !student.includes(search)) continue;
    if (lesson && lesson !== result.lessonId) continue;
    if (stage && stage !== result.stage) continue;

    const row = body.insertRow();
    addCell(row, result.student);
    addCell(row, result.lesson);
    addCell(row, stages[result.stage]);
    showGrade(addCell(row, ""), result);
    addCell(row, result.penalty);
    addCell(row, formatDate(result.date));
    showDetails(addCell(row, ""), result.details);
    shown++;
  }

  element("results-count").textContent = "Показано: " + shown + " из " + results.length;
  element("empty-results").hidden = shown > 0;
}

function showData(data) {
  results = prepareResults(data);
  element("students-count").textContent = data.overview.student_count ?? data.overview.students?.length ?? 0;
  element("theory-count").textContent = data.overview.theory_attempts ?? data.theory.length;
  element("practice-count").textContent = data.overview.practice_attempts ?? data.practice.length;
  fillLessons();
  renderResults();
}

async function loadData(currentSession) {
  // отсутствие зачёта на сервере не мешает показывать теорию и практику
  let courseMessage = "";
  const courseRequest = request("/teacher/course/results").then(readList).catch(error => {
    if (error.status === 401) throw error;
    courseMessage = "Результаты зачёта пока недоступны.";
    return [];
  });
  const [overview, practice, theory, courses] = await Promise.all([
    request("/teacher/overview"),
    request("/teacher/results").then(readList),
    request("/teacher/theory/results").then(readList),
    courseRequest
  ]);

  // ответ от предыдущего входа не должен возвращать старые данные на экран
  if (currentSession !== session) return false;
  showData({ overview, practice, theory, courses });
  message("dashboard-message", courseMessage, Boolean(courseMessage));
  return true;
}

function showAccount(name) {
  element("account-name").textContent = name;
  element("logout-button").hidden = false;
  element("login-view").hidden = true;
}

function showDashboard(name) {
  showAccount(name);
  element("dashboard").hidden = false;
  element("refresh-button").disabled = false;
}

function resetFilters() {
  element("student-filter").value = "";
  element("lesson-filter").value = "";
  element("stage-filter").value = "";
  renderResults();
}

// при выходе очищаем ключ входа и результаты на экране
function showLogin(text = "", isError = false) {
  const oldToken = token;
  session++;
  token = "";
  demoMode = false;
  results = [];
  element("dashboard").hidden = true;
  element("admin-view").hidden = true;
  element("create-user-form").reset();
  element("create-user-form").hidden = true;
  element("admin-panel-button").setAttribute("aria-expanded", "false");
  element("new-user-group").replaceChildren(new Option("Выберите группу", ""));
  element("new-user-group").disabled = false;
  element("create-user-button").disabled = false;
  message("create-user-message", "");
  element("login-view").hidden = false;
  element("logout-button").hidden = true;
  element("account-name").textContent = "";
  element("password").value = "";
  fillLessons();
  resetFilters();
  message("dashboard-message", "");
  message("login-message", text, isError);
  if (oldToken) request("/auth/logout", "POST", null, oldToken).catch(() => {});
}

function showDemo() {
  demoMode = true;
  showData(demoData);
  showDashboard("Демонстрационный режим");
  message("dashboard-message", "Учебный пример с вымышленными результатами.");
}

async function login(event) {
  event.preventDefault();
  if (localPage) {
    message("login-message", "Для входа откройте кабинет на сервере. На этом компьютере доступен пример.");
    return;
  }

  const button = element("login-button");
  // номер входа помогает отличать новые ответы от старых
  const currentSession = ++session;
  button.disabled = true;
  message("login-message", "Входим в кабинет…");

  try {
    const auth = await request("/auth/login", "POST", {
      username: element("username").value.trim(),
      password: element("password").value
    });
    if (currentSession !== session) return;
    if (!auth || !auth.access_token) throw new Error("Сервер не вернул ключ входа");
    token = auth.access_token;
    if (auth.user?.role === "admin") {
      showAccount(auth.user.display_name || auth.user.username || "Администратор");
      element("admin-view").hidden = false;
      return;
    }
    // журнал открывается только с ролью преподавателя
    if (auth.user?.role !== "teacher") {
      showLogin("Для входа нужен аккаунт преподавателя или администратора.", true);
      return;
    }
    if (await loadData(currentSession)) {
      showDashboard(auth.user.display_name || auth.user.username || "Преподаватель");
    }
  } catch (error) {
    if (currentSession === session) {
      const text = error.status === 401 && !token ? "Неверный логин или пароль." : errorText(error);
      showLogin(text, true);
    }
  } finally {
    element("password").value = "";
    button.disabled = false;
  }
}

async function refresh() {
  if (demoMode) {
    showDemo();
    return;
  }

  const currentSession = session;
  const button = element("refresh-button");
  button.disabled = true;
  message("dashboard-message", "Обновляем результаты…");
  try {
    await loadData(currentSession);
  } catch (error) {
    if (currentSession !== session) return;
    if (error.status === 401) showLogin(errorText(error), true);
    else message("dashboard-message", errorText(error) + " Показаны последние загруженные данные.", true);
  } finally {
    if (currentSession === session) button.disabled = false;
  }
}

function toggleAdminPanel() {
  const form = element("create-user-form");
  form.hidden = !form.hidden;
  element("admin-panel-button").setAttribute("aria-expanded", String(!form.hidden));
  if (form.hidden) return;
  element("new-user-role").focus();
  const groupField = element("new-user-group");
  if (groupField.options.length === 1 && !groupField.disabled) loadGroups();
}

// в списке показываем группы которые уже есть на сервере
async function loadGroups() {
  const currentSession = session;
  const groupField = element("new-user-group");
  const button = element("create-user-button");
  groupField.disabled = true;
  button.disabled = true;
  message("create-user-message", "Загружаем группы…");
  try {
    const data = await request("/admin/groups");
    if (currentSession !== session) return;
    for (const group of data.groups) {
      groupField.add(new Option(group.name + " (" + group.code + ")", group.code));
    }
    message("create-user-message", data.groups.length ? "" : "На сервере пока нет групп.");
  } catch (error) {
    if (currentSession !== session) return;
    if (error.status === 401) showLogin(errorText(error), true);
    else if (error.status === 403) message("create-user-message", errorText(error), true);
    else message("create-user-message", "Не удалось загрузить группы. Закройте панель и откройте снова.", true);
  } finally {
    if (currentSession === session) {
      groupField.disabled = false;
      button.disabled = groupField.options.length === 1;
    }
  }
}

// отправляем данные формы на сервер и показываем результат создания
async function createUser(event) {
  event.preventDefault();
  const form = element("create-user-form");
  const button = element("create-user-button");
  if (form.hidden || element("admin-view").hidden || button.disabled) return;

  const user = {
    role: element("new-user-role").value,
    display_name: element("new-user-name").value.trim(),
    group_code: element("new-user-group").value,
    username: element("new-user-login").value.trim(),
    password: element("new-user-password").value
  };
  if (!user.display_name || !user.group_code || !user.username) {
    message("create-user-message", "Укажите имя и логин и выберите группу.", true);
    return;
  }
  if (new TextEncoder().encode(user.password).length > 72) {
    message("create-user-message", "Пароль слишком длинный. Допустимо до 72 байт.", true);
    return;
  }

  const currentSession = session;
  button.disabled = true;
  message("create-user-message", "Создаём учётную запись…");
  try {
    await request("/admin/users", "POST", user);
    if (currentSession !== session) return;
    form.reset();
    message("create-user-message", "Учётная запись «" + user.username + "» создана.");
  } catch (error) {
    if (currentSession !== session) return;
    if (error.status === 401) {
      showLogin(errorText(error), true);
      return;
    }
    let text = "Не удалось создать пользователя. Попробуйте ещё раз.";
    if (error.status === 403) text = "Создавать пользователей может только администратор.";
    if (error.status === 409) text = "Этот логин уже занят.";
    if (error.status === 400 || error.status === 422) text = error.detail || "Проверьте данные в форме.";
    message("create-user-message", text, true);
  } finally {
    if (currentSession === session) button.disabled = false;
  }
}

// связываем поля и кнопки с функциями страницы
element("login-form").addEventListener("submit", login);
element("logout-button").addEventListener("click", () => showLogin());
element("admin-panel-button").addEventListener("click", toggleAdminPanel);
element("create-user-form").addEventListener("submit", createUser);
element("demo-button").addEventListener("click", showDemo);
element("refresh-button").addEventListener("click", refresh);
element("student-filter").addEventListener("input", renderResults);
element("lesson-filter").addEventListener("change", renderResults);
element("stage-filter").addEventListener("change", renderResults);
element("reset-filters").addEventListener("click", resetFilters);

element("demo-button").hidden = !localPage;
if (localPage) showDemo();
else showLogin();
