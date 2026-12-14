<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="zh_TW" sourcelanguage="en_US">
    <context>
        <name>BaiduPaddleOcrClient</name>
        <message>
            <source>A screenshot and PaddleOCR Access Token are required</source>
            <translation>需要截圖和 PaddleOCR 存取權杖</translation>
        </message>
        <message>
            <source>AI Studio Access Token rejected (HTTP 401)</source>
            <translation>AI Studio 存取權杖無效（HTTP 401）</translation>
        </message>
        <message>
            <source>AI Studio daily OCR quota exhausted (12001 / HTTP 403)</source>
            <translation>AI Studio 今日辨識額度已用完（12001 / HTTP 403）</translation>
        </message>
        <message>
            <source>AI Studio does not support the selected model (10007)</source>
            <translation>AI Studio 不支援所選模型（10007）</translation>
        </message>
        <message>
            <source>AI Studio job queue is full (10010); retry later</source>
            <translation>AI Studio 工作佇列已滿（10010），請稍後重試</translation>
        </message>
        <message>
            <source>AI Studio rate limit (12002 / HTTP 429), retry later</source>
            <translation>AI Studio 請求過於頻繁（12002 / HTTP 429），請稍後重試</translation>
        </message>
        <message>
            <source>All compatible PaddleOCR models reached their daily quota (12001)</source>
            <translation>所有相容的 PaddleOCR 模型均已達每日額度（12001）</translation>
        </message>
        <message>
            <source>Invalid PaddleOCR JSONL document</source>
            <translation>PaddleOCR JSONL 文件無效</translation>
        </message>
        <message>
            <source>PaddleOCR API URL must be HTTPS (or localhost for testing)</source>
            <translation>PaddleOCR API 位址必須使用 HTTPS（本機測試除外）</translation>
        </message>
        <message>
            <source>PaddleOCR API failed (HTTP %1, code %2): %3</source>
            <translation>PaddleOCR API 請求失敗（HTTP %1，錯誤碼 %2）：%3</translation>
        </message>
        <message>
            <source>PaddleOCR JSONL has no recognized text or document Markdown</source>
            <translation>PaddleOCR JSONL 不包含辨識文字或文件 Markdown</translation>
        </message>
        <message>
            <source>PaddleOCR job timed out</source>
            <translation>PaddleOCR 辨識工作逾時</translation>
        </message>
        <message>
            <source>PaddleOCR response exceeds 8 MiB</source>
            <translation>PaddleOCR 回應超過 8 MiB</translation>
        </message>
        <message>
            <source>PaddleOCR response has no jobId</source>
            <translation>PaddleOCR 回應缺少工作 ID</translation>
        </message>
        <message>
            <source>PaddleOCR result download failed (HTTP %1): %2</source>
            <translation>PaddleOCR 結果下載失敗（HTTP %1）：%2</translation>
        </message>
        <message>
            <source>PaddleOCR returned empty Markdown</source>
            <translation>PaddleOCR 傳回的 Markdown 為空</translation>
        </message>
        <message>
            <source>PaddleOCR returned no valid JSONL or Markdown URL</source>
            <translation>PaddleOCR 未傳回有效的 JSONL 或 Markdown 位址</translation>
        </message>
        <message>
            <source>The PaddleOCR service returned an error</source>
            <translation>PaddleOCR 服務傳回錯誤</translation>
        </message>
        <message>
            <source>Unable to prepare PNG image (15 MiB limit)</source>
            <translation>無法準備 PNG 影像（上限 15 MiB）</translation>
        </message>
        <message>
            <source>Unsupported PaddleOCR model</source>
            <translation>不支援的 PaddleOCR 模型</translation>
        </message>
        <message>
            <source>Unsupported PaddleOCR output format</source>
            <translation>不支援的 PaddleOCR 輸出格式</translation>
        </message>
    </context>
    <context>
        <name>CloudOcrSettingsWidget</name>
        <message>
            <source>Access Token</source>
            <translation>存取權杖</translation>
        </message>
        <message>
            <source>Advanced settings</source>
            <translation>進階設定</translation>
        </message>
        <message>
            <source>Automatic</source>
            <translation>自動選擇</translation>
        </message>
        <message>
            <source>Automatic selects a compatible model and switches on daily quota exhaustion.</source>
            <translation>自動選擇相容模型，達到每日配額後切換。</translation>
        </message>
        <message>
            <source>Connection failed: %1</source>
            <translation>連線失敗：%1</translation>
        </message>
        <message>
            <source>Connection successful. Model: %1</source>
            <translation>連線成功，辨識模型：%1</translation>
        </message>
        <message>
            <source>Could not securely save PaddleOCR configuration.</source>
            <translation>無法安全儲存 PaddleOCR 設定。</translation>
        </message>
        <message>
            <source>Enter a valid HTTPS API URL. Changes have not been saved.</source>
            <translation>請輸入有效的 HTTPS API 位址。變更尚未儲存。</translation>
        </message>
        <message>
            <source>Enter a valid HTTPS URL and Access Token before testing.</source>
            <translation>請先輸入有效的 HTTPS 位址和存取權杖。</translation>
        </message>
        <message>
            <source>Enter your PaddleOCR access token and API URL, then test the connection. Settings are saved automatically. Online OCR sends images to this service.</source>
            <translation>填寫 PaddleOCR 存取權杖和 API 位址，然後測試連線。設定會自動儲存。線上辨識會向此服務傳送圖片。</translation>
        </message>
        <message>
            <source>Get Access Token</source>
            <translation>取得存取權杖</translation>
        </message>
        <message>
            <source>HTML (local conversion)</source>
            <translation>HTML（本機轉換）</translation>
        </message>
        <message>
            <source>Hide advanced settings</source>
            <translation>收起進階設定</translation>
        </message>
        <message>
            <source>Open the official AI Studio Access Token page</source>
            <translation>開啟 AI Studio 官方存取權杖頁面</translation>
        </message>
        <message>
            <source>Output format</source>
            <translation>輸出格式</translation>
        </message>
        <message>
            <source>PaddleOCR AI Studio API URL</source>
            <translation>PaddleOCR AI Studio API 位址</translation>
        </message>
        <message>
            <source>PaddleOCR model</source>
            <translation>PaddleOCR 模型</translation>
        </message>
        <message>
            <source>Plain text</source>
            <translation>純文字</translation>
        </message>
        <message>
            <source>Sends a small OCR sample directly to the selected PaddleOCR provider; this can consume API quota.</source>
            <translation>將一張小型測試影像直接傳送至 PaddleOCR，可能消耗 API 額度。</translation>
        </message>
        <message>
            <source>Test connection</source>
            <translation>測試連線</translation>
        </message>
        <message>
            <source>Testing the OCR service...</source>
            <translation>正在測試辨識服務…</translation>
        </message>
        <message>
            <source>The OCR service returned an empty result.</source>
            <translation>辨識服務傳回空結果。</translation>
        </message>
    </context>
</TS>
