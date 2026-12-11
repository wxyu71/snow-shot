<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="ru" sourcelanguage="en_US">
    <context>
        <name>BaiduPaddleOcrClient</name>
        <message>
            <source>A screenshot and PaddleOCR Access Token are required</source>
            <translation>Для работы необходимы снимок экрана и токен доступа PaddleOCR.</translation>
        </message>
        <message>
            <source>AI Studio Access Token rejected (HTTP 401)</source>
            <translation>Токен доступа AI Studio отклонён (HTTP 401)</translation>
        </message>
        <message>
            <source>AI Studio daily OCR quota exhausted (12001 / HTTP 403)</source>
            <translation>Дневная квота OCR AI Studio исчерпана (12001 / HTTP 403)</translation>
        </message>
        <message>
            <source>AI Studio does not support the selected model (10007)</source>
            <translation>AI Studio не поддерживает выбранную модель (10007)</translation>
        </message>
        <message>
            <source>AI Studio job queue is full (10010); retry later</source>
            <translation>Очередь заданий AI Studio переполнена (10010); повторите попытку позже</translation>
        </message>
        <message>
            <source>AI Studio rate limit (12002 / HTTP 429), retry later</source>
            <translation>Превышен лимит запросов AI Studio (12002 / HTTP 429); повторите попытку позже</translation>
        </message>
        <message>
            <source>All compatible PaddleOCR models reached their daily quota (12001)</source>
            <translation>Для всех совместимых моделей PaddleOCR исчерпана дневная квота (12001)</translation>
        </message>
        <message>
            <source>Invalid PaddleOCR JSONL document</source>
            <translation>Некорректный документ PaddleOCR JSONL</translation>
        </message>
        <message>
            <source>PaddleOCR API URL must be HTTPS (or localhost for testing)</source>
            <translation>URL API PaddleOCR должен использовать HTTPS (или localhost для тестирования)</translation>
        </message>
        <message>
            <source>PaddleOCR API failed (HTTP %1, code %2): %3</source>
            <translation>Ошибка API PaddleOCR (HTTP %1, код %2): %3</translation>
        </message>
        <message>
            <source>PaddleOCR JSONL has no recognized text or document Markdown</source>
            <translation>В JSONL от PaddleOCR нет распознанного текста или Markdown документа</translation>
        </message>
        <message>
            <source>PaddleOCR job timed out</source>
            <translation>Истекло время ожидания задания PaddleOCR</translation>
        </message>
        <message>
            <source>PaddleOCR response exceeds 8 MiB</source>
            <translation>Ответ PaddleOCR превышает 8 МиБ</translation>
        </message>
        <message>
            <source>PaddleOCR response has no jobId</source>
            <translation>В ответе PaddleOCR отсутствует jobId</translation>
        </message>
        <message>
            <source>PaddleOCR result download failed (HTTP %1): %2</source>
            <translation>Не удалось загрузить результат PaddleOCR (HTTP %1): %2</translation>
        </message>
        <message>
            <source>PaddleOCR returned empty Markdown</source>
            <translation>PaddleOCR вернул пустой Markdown</translation>
        </message>
        <message>
            <source>PaddleOCR returned no valid JSONL or Markdown URL</source>
            <translation>PaddleOCR не вернул допустимый JSONL или URL Markdown</translation>
        </message>
        <message>
            <source>The PaddleOCR service returned an error</source>
            <translation>Сервис PaddleOCR вернул ошибку</translation>
        </message>
        <message>
            <source>Unable to prepare PNG image (15 MiB limit)</source>
            <translation>Не удалось подготовить изображение PNG (лимит — 15 МиБ)</translation>
        </message>
        <message>
            <source>Unsupported PaddleOCR model</source>
            <translation>Неподдерживаемая модель PaddleOCR</translation>
        </message>
        <message>
            <source>Unsupported PaddleOCR output format</source>
            <translation>Неподдерживаемый формат вывода PaddleOCR</translation>
        </message>
    </context>
    <context>
        <name>CloudOcrSettingsWidget</name>
        <message>
            <source>Access Token</source>
            <translation>Токен доступа</translation>
        </message>
        <message>
            <source>Advanced settings</source>
            <translation>Дополнительные настройки</translation>
        </message>
        <message>
            <source>Automatic</source>
            <translation>Автоматически</translation>
        </message>
        <message>
            <source>Automatic selects a compatible model and switches on daily quota exhaustion.</source>
            <translation>Автоматический режим выбирает совместимую модель и переключается на другую при исчерпании дневной квоты.</translation>
        </message>
        <message>
            <source>Connection failed: %1</source>
            <translation>Не удалось подключиться: %1</translation>
        </message>
        <message>
            <source>Connection successful. Model: %1</source>
            <translation>Соединение установлено. Модель: %1</translation>
        </message>
        <message>
            <source>Could not securely save PaddleOCR configuration.</source>
            <translation>Не удалось безопасно сохранить настройки PaddleOCR.</translation>
        </message>
        <message>
            <source>Enter a valid HTTPS API URL. Changes have not been saved.</source>
            <translation>Введите действительный HTTPS URL API. Изменения не сохранены.</translation>
        </message>
        <message>
            <source>Enter a valid HTTPS URL and Access Token before testing.</source>
            <translation>Перед проверкой введите корректный HTTPS URL и токен доступа.</translation>
        </message>
        <message>
            <source>Enter your PaddleOCR access token and API URL, then test the connection. Settings are saved automatically. Online OCR sends images to this service.</source>
            <translation>Введите токен доступа и URL API PaddleOCR, затем проверьте подключение. Настройки сохраняются автоматически. Онлайн-OCR отправляет изображения в этот сервис.</translation>
        </message>
        <message>
            <source>Get Access Token</source>
            <translation>Получить токен доступа</translation>
        </message>
        <message>
            <source>HTML (local conversion)</source>
            <translation>HTML (локальное преобразование)</translation>
        </message>
        <message>
            <source>Hide advanced settings</source>
            <translation>Скрыть дополнительные настройки</translation>
        </message>
        <message>
            <source>Open the official AI Studio Access Token page</source>
            <translation>Открыть официальную страницу токена доступа AI Studio</translation>
        </message>
        <message>
            <source>Output format</source>
            <translation>Формат вывода</translation>
        </message>
        <message>
            <source>PaddleOCR AI Studio API URL</source>
            <translation>URL API PaddleOCR AI Studio</translation>
        </message>
        <message>
            <source>PaddleOCR model</source>
            <translation>Модель PaddleOCR</translation>
        </message>
        <message>
            <source>Plain text</source>
            <translation>Обычный текст</translation>
        </message>
        <message>
            <source>Sends a small OCR sample directly to the selected PaddleOCR provider; this can consume API quota.</source>
            <translation>Отправляет небольшой образец для распознавания текста напрямую выбранному провайдеру PaddleOCR; это может расходовать квоту API.</translation>
        </message>
        <message>
            <source>Test connection</source>
            <translation>Проверить соединение</translation>
        </message>
        <message>
            <source>Testing the OCR service...</source>
            <translation>Проверка службы OCR...</translation>
        </message>
        <message>
            <source>The OCR service returned an empty result.</source>
            <translation>Служба OCR вернула пустой результат.</translation>
        </message>
    </context>
</TS>
