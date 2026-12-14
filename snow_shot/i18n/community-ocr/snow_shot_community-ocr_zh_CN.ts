<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="zh_CN" sourcelanguage="en_US">
    <context>
        <name>BaiduPaddleOcrClient</name>
        <message>
            <source>A screenshot and PaddleOCR Access Token are required</source>
            <translation>需要截图和 PaddleOCR 访问令牌</translation>
        </message>
        <message>
            <source>AI Studio Access Token rejected (HTTP 401)</source>
            <translation>AI Studio 访问令牌无效（HTTP 401）</translation>
        </message>
        <message>
            <source>AI Studio daily OCR quota exhausted (12001 / HTTP 403)</source>
            <translation>AI Studio 今日识别额度已用完（12001 / HTTP 403）</translation>
        </message>
        <message>
            <source>AI Studio does not support the selected model (10007)</source>
            <translation>AI Studio 不支持所选模型（10007）</translation>
        </message>
        <message>
            <source>AI Studio job queue is full (10010); retry later</source>
            <translation>AI Studio 任务队列已满（10010），请稍后重试</translation>
        </message>
        <message>
            <source>AI Studio rate limit (12002 / HTTP 429), retry later</source>
            <translation>AI Studio 请求过于频繁（12002 / HTTP 429），请稍后重试</translation>
        </message>
        <message>
            <source>All compatible PaddleOCR models reached their daily quota (12001)</source>
            <translation>所有兼容的 PaddleOCR 模型均已达到每日额度（12001）</translation>
        </message>
        <message>
            <source>Invalid PaddleOCR JSONL document</source>
            <translation>PaddleOCR JSONL 文档无效</translation>
        </message>
        <message>
            <source>PaddleOCR API URL must be HTTPS (or localhost for testing)</source>
            <translation>PaddleOCR API 地址必须使用 HTTPS（本地测试除外）</translation>
        </message>
        <message>
            <source>PaddleOCR API failed (HTTP %1, code %2): %3</source>
            <translation>PaddleOCR API 请求失败（HTTP %1，错误码 %2）：%3</translation>
        </message>
        <message>
            <source>PaddleOCR JSONL has no recognized text or document Markdown</source>
            <translation>PaddleOCR JSONL 不包含识别文字或文档 Markdown</translation>
        </message>
        <message>
            <source>PaddleOCR job timed out</source>
            <translation>PaddleOCR 识别任务超时</translation>
        </message>
        <message>
            <source>PaddleOCR response exceeds 8 MiB</source>
            <translation>PaddleOCR 响应超过 8 MiB</translation>
        </message>
        <message>
            <source>PaddleOCR response has no jobId</source>
            <translation>PaddleOCR 响应缺少任务 ID</translation>
        </message>
        <message>
            <source>PaddleOCR result download failed (HTTP %1): %2</source>
            <translation>PaddleOCR 结果下载失败（HTTP %1）：%2</translation>
        </message>
        <message>
            <source>PaddleOCR returned empty Markdown</source>
            <translation>PaddleOCR 返回的 Markdown 为空</translation>
        </message>
        <message>
            <source>PaddleOCR returned no valid JSONL or Markdown URL</source>
            <translation>PaddleOCR 未返回有效的 JSONL 或 Markdown 地址</translation>
        </message>
        <message>
            <source>The PaddleOCR service returned an error</source>
            <translation>PaddleOCR 服务返回错误</translation>
        </message>
        <message>
            <source>Unable to prepare PNG image (15 MiB limit)</source>
            <translation>无法准备 PNG 图像（上限 15 MiB）</translation>
        </message>
        <message>
            <source>Unsupported PaddleOCR model</source>
            <translation>不支持的 PaddleOCR 模型</translation>
        </message>
        <message>
            <source>Unsupported PaddleOCR output format</source>
            <translation>不支持的 PaddleOCR 输出格式</translation>
        </message>
    </context>
    <context>
        <name>CloudOcrSettingsWidget</name>
        <message>
            <source>Access Token</source>
            <translation>访问令牌</translation>
        </message>
        <message>
            <source>Advanced settings</source>
            <translation>高级设置</translation>
        </message>
        <message>
            <source>Automatic</source>
            <translation>自动选择</translation>
        </message>
        <message>
            <source>Automatic selects a compatible model and switches on daily quota exhaustion.</source>
            <translation>自动选择兼容模型，达到每日配额后切换。</translation>
        </message>
        <message>
            <source>Connection failed: %1</source>
            <translation>连接失败：%1</translation>
        </message>
        <message>
            <source>Connection successful. Model: %1</source>
            <translation>连接成功，识别模型：%1</translation>
        </message>
        <message>
            <source>Could not securely save PaddleOCR configuration.</source>
            <translation>无法安全保存 PaddleOCR 配置。</translation>
        </message>
        <message>
            <source>Enter a valid HTTPS API URL. Changes have not been saved.</source>
            <translation>请输入有效的 HTTPS API 地址。更改尚未保存。</translation>
        </message>
        <message>
            <source>Enter a valid HTTPS URL and Access Token before testing.</source>
            <translation>请先输入有效的 HTTPS 地址和访问令牌。</translation>
        </message>
        <message>
            <source>Enter your PaddleOCR access token and API URL, then test the connection. Settings are saved automatically. Online OCR sends images to this service.</source>
            <translation>填写 PaddleOCR 访问令牌和 API 地址，然后测试连接。设置会自动保存。在线识别会向此服务发送图片。</translation>
        </message>
        <message>
            <source>Get Access Token</source>
            <translation>获取访问令牌</translation>
        </message>
        <message>
            <source>HTML (local conversion)</source>
            <translation>HTML（本地转换）</translation>
        </message>
        <message>
            <source>Hide advanced settings</source>
            <translation>收起高级设置</translation>
        </message>
        <message>
            <source>Open the official AI Studio Access Token page</source>
            <translation>打开 AI Studio 官方访问令牌页面</translation>
        </message>
        <message>
            <source>Output format</source>
            <translation>输出格式</translation>
        </message>
        <message>
            <source>PaddleOCR AI Studio API URL</source>
            <translation>PaddleOCR AI Studio API 地址</translation>
        </message>
        <message>
            <source>PaddleOCR model</source>
            <translation>PaddleOCR 模型</translation>
        </message>
        <message>
            <source>Plain text</source>
            <translation>纯文本</translation>
        </message>
        <message>
            <source>Sends a small OCR sample directly to the selected PaddleOCR provider; this can consume API quota.</source>
            <translation>将一张小型测试图像直接发送至 PaddleOCR，可能消耗 API 额度。</translation>
        </message>
        <message>
            <source>Test connection</source>
            <translation>测试连接</translation>
        </message>
        <message>
            <source>Testing the OCR service...</source>
            <translation>正在测试识别服务…</translation>
        </message>
        <message>
            <source>The OCR service returned an empty result.</source>
            <translation>识别服务返回空结果。</translation>
        </message>
    </context>
</TS>
