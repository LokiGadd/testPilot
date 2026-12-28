#include <windows.h>
#include <winhttp.h>
#include <algorithm>
#include <string>
#include <thread>
#include <vector>

namespace {
constexpr int ID_URL = 100;
constexpr int ID_METHOD = 101;
constexpr int ID_HEADERS = 102;
constexpr int ID_BODY = 103;
constexpr int ID_RESPONSE = 104;
constexpr int ID_SEND = 105;
constexpr int ID_STATUS = 106;
constexpr UINT WM_REQUEST_COMPLETE = WM_APP + 1;
constexpr int IDI_TESTPILOT = 200;

constexpr COLORREF TP_COLOR_BACKGROUND = RGB(20, 25, 33);
constexpr COLORREF TP_COLOR_PANEL = RGB(28, 35, 46);
constexpr COLORREF TP_COLOR_INPUT = RGB(36, 45, 58);
constexpr COLORREF TP_COLOR_TEXT = RGB(229, 235, 242);
constexpr COLORREF TP_COLOR_MUTED = RGB(151, 166, 184);
constexpr COLORREF TP_COLOR_ACCENT = RGB(41, 190, 163);

struct RequestResult {
    std::wstring status;
    std::wstring headers;
    std::wstring body;
};

HWND urlInput;
HWND methodInput;
HWND headersInput;
HWND bodyInput;
HWND responseOutput;
HWND statusOutput;
HWND sendButton;
HFONT uiFont;
HFONT monoFont;
HBRUSH backgroundBrush;
HBRUSH panelBrush;
HBRUSH inputBrush;
HBRUSH buttonBrush;

std::wstring readControl(HWND control) {
    int length = GetWindowTextLengthW(control);
    std::wstring value(length, L'\0');
    GetWindowTextW(control, value.data(), length + 1);
    return value;
}

std::string toUtf8(const std::wstring& value) {
    if (value.empty()) return {};
    int length = WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    std::string result(length, '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), length, nullptr, nullptr);
    return result;
}

std::wstring fromUtf8(const std::string& value) {
    if (value.empty()) return {};
    int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0);
    UINT codePage = CP_UTF8;
    if (length == 0) {
        codePage = CP_ACP;
        length = MultiByteToWideChar(codePage, 0, value.data(), static_cast<int>(value.size()), nullptr, 0);
    }
    std::wstring result(length, L'\0');
    MultiByteToWideChar(codePage, 0, value.data(), static_cast<int>(value.size()), result.data(), length);
    return result;
}

std::wstring winHttpError(const wchar_t* operation, DWORD error) {
    wchar_t message[256] = {};
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, error, 0, message, 256, nullptr);
    return std::wstring(operation) + L" failed (" + std::to_wstring(error) + L"): " + message;
}

RequestResult sendRequest(const std::wstring& url, const std::wstring& method,
                          const std::wstring& headers, const std::wstring& body) {
    RequestResult result;
    URL_COMPONENTS parts = {};
    parts.dwStructSize = sizeof(parts);
    wchar_t host[256] = {};
    wchar_t path[2048] = {};
    wchar_t extraInfo[2048] = {};
    parts.lpszHostName = host;
    parts.dwHostNameLength = ARRAYSIZE(host);
    parts.lpszUrlPath = path;
    parts.dwUrlPathLength = ARRAYSIZE(path);
    parts.lpszExtraInfo = extraInfo;
    parts.dwExtraInfoLength = ARRAYSIZE(extraInfo);

    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts)) {
        result.status = winHttpError(L"Invalid URL", GetLastError());
        return result;
    }

    HINTERNET session = WinHttpOpen(L"testPilot/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) {
        result.status = winHttpError(L"WinHttpOpen", GetLastError());
        return result;
    }
    WinHttpSetTimeouts(session, 10000, 10000, 30000, 30000);

    std::wstring requestPath = path;
    requestPath += extraInfo;
    HINTERNET connection = WinHttpConnect(session, host, parts.nPort, 0);
    HINTERNET request = connection ? WinHttpOpenRequest(
        connection, method.c_str(), requestPath.c_str(), nullptr, WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES, parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0) : nullptr;
    std::string bodyBytes = toUtf8(body);
    BOOL sent = request && WinHttpSendRequest(request,
        headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(),
        headers.empty() ? 0 : static_cast<DWORD>(-1L),
        bodyBytes.empty() ? WINHTTP_NO_REQUEST_DATA : bodyBytes.data(),
        static_cast<DWORD>(bodyBytes.size()), static_cast<DWORD>(bodyBytes.size()), 0);

    if (!sent || !WinHttpReceiveResponse(request, nullptr)) {
        result.status = winHttpError(L"HTTP request", GetLastError());
    } else {
        DWORD statusCode = 0;
        DWORD statusSize = sizeof(statusCode);
        WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
        result.status = L"HTTP " + std::to_wstring(statusCode);

        DWORD headerSize = 0;
        WinHttpQueryHeaders(request, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX,
                            nullptr, &headerSize, WINHTTP_NO_HEADER_INDEX);
        if (GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
            std::vector<wchar_t> rawHeaders(headerSize / sizeof(wchar_t));
            if (WinHttpQueryHeaders(request, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX,
                                    rawHeaders.data(), &headerSize, WINHTTP_NO_HEADER_INDEX)) {
                result.headers.assign(rawHeaders.data());
            }
        }

        std::string responseBytes;
        DWORD available = 0;
        while (WinHttpQueryDataAvailable(request, &available) && available > 0) {
            std::string chunk(available, '\0');
            DWORD read = 0;
            if (!WinHttpReadData(request, chunk.data(), available, &read)) break;
            responseBytes.append(chunk.data(), read);
        }
        result.body = fromUtf8(responseBytes);
    }

    if (request) WinHttpCloseHandle(request);
    if (connection) WinHttpCloseHandle(connection);
    WinHttpCloseHandle(session);
    return result;
}

void layoutControls(HWND window) {
    RECT client;
    GetClientRect(window, &client);
    int width = client.right - client.left;
    int height = client.bottom - client.top;
    int margin = 24;
    int fieldWidth = width - margin * 2;
    int responseTop = 310;
    MoveWindow(urlInput, margin, 46, fieldWidth - 220, 32, TRUE);
    MoveWindow(methodInput, margin, 94, 110, 32, TRUE);
    MoveWindow(sendButton, margin + 124, 94, 112, 32, TRUE);
    MoveWindow(headersInput, margin, 148, fieldWidth, 76, TRUE);
    MoveWindow(bodyInput, margin, 250, fieldWidth, 76, TRUE);
    MoveWindow(statusOutput, margin, responseTop, fieldWidth, 26, TRUE);
    MoveWindow(responseOutput, margin, responseTop + 34, fieldWidth, std::max(80, height - responseTop - 52), TRUE);
}

void addLabel(HWND parent, const wchar_t* text, int y) {
    HWND label = CreateWindowW(L"STATIC", text, WS_CHILD | WS_VISIBLE, 24, y, 300, 22, parent, nullptr, nullptr, nullptr);
    SendMessageW(label, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont), TRUE);
}

LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_CREATE:
        uiFont = CreateFontW(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        monoFont = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH, L"Cascadia Mono");
        backgroundBrush = CreateSolidBrush(TP_COLOR_BACKGROUND);
        panelBrush = CreateSolidBrush(TP_COLOR_PANEL);
        inputBrush = CreateSolidBrush(TP_COLOR_INPUT);
        buttonBrush = CreateSolidBrush(TP_COLOR_ACCENT);
        addLabel(window, L"REQUEST URL", 18);
        urlInput = CreateWindowW(L"EDIT", L"https://httpbin.org/get", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                                 18, 42, 600, 30, window, reinterpret_cast<HMENU>(ID_URL), nullptr, nullptr);
        SendMessageW(urlInput, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont), TRUE);
        addLabel(window, L"METHOD", 68);
        methodInput = CreateWindowW(L"COMBOBOX", L"GET", WS_CHILD | WS_VISIBLE | WS_BORDER | CBS_DROPDOWNLIST,
                                    18, 86, 110, 200, window, reinterpret_cast<HMENU>(ID_METHOD), nullptr, nullptr);
        SendMessageW(methodInput, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont), TRUE);
        for (const wchar_t* method : {L"GET", L"POST", L"PUT", L"PATCH", L"DELETE", L"HEAD", L"OPTIONS"})
            SendMessageW(methodInput, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(method));
        SendMessageW(methodInput, CB_SETCURSEL, 0, 0);
        sendButton = CreateWindowW(L"BUTTON", L"Send", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON | BS_OWNERDRAW,
                                   142, 86, 112, 30, window, reinterpret_cast<HMENU>(ID_SEND), nullptr, nullptr);
        SendMessageW(sendButton, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont), TRUE);
        addLabel(window, L"HEADERS  /  ONE PER LINE", 124);
        headersInput = CreateWindowW(L"EDIT", L"Accept: application/json\r\nContent-Type: application/json",
                                     WS_CHILD | WS_VISIBLE | WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL,
                                     18, 132, 600, 72, window, reinterpret_cast<HMENU>(ID_HEADERS), nullptr, nullptr);
        SendMessageW(headersInput, WM_SETFONT, reinterpret_cast<WPARAM>(monoFont), TRUE);
        addLabel(window, L"REQUEST BODY", 226);
        bodyInput = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL,
                                  18, 226, 600, 68, window, reinterpret_cast<HMENU>(ID_BODY), nullptr, nullptr);
        SendMessageW(bodyInput, WM_SETFONT, reinterpret_cast<WPARAM>(monoFont), TRUE);
        addLabel(window, L"RESPONSE", 288);
        statusOutput = CreateWindowW(L"STATIC", L"Ready", WS_CHILD | WS_VISIBLE, 18, 310, 600, 26,
                                     window, reinterpret_cast<HMENU>(ID_STATUS), nullptr, nullptr);
        SendMessageW(statusOutput, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont), TRUE);
        responseOutput = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,
                                       18, 344, 600, 300, window, reinterpret_cast<HMENU>(ID_RESPONSE), nullptr, nullptr);
        SendMessageW(responseOutput, WM_SETFONT, reinterpret_cast<WPARAM>(monoFont), TRUE);
        layoutControls(window);
        break;
    case WM_SIZE:
        layoutControls(window);
        break;
    case WM_COMMAND:
        if (LOWORD(wParam) == ID_SEND && HIWORD(wParam) == BN_CLICKED) {
            std::wstring url = readControl(urlInput);
            std::wstring method = readControl(methodInput);
            std::wstring headers = readControl(headersInput);
            std::wstring body = readControl(bodyInput);
            EnableWindow(sendButton, FALSE);
            SetWindowTextW(statusOutput, L"Sending...");
            std::thread([window, url, method, headers, body]() {
                auto* result = new RequestResult(sendRequest(url, method, headers, body));
                PostMessageW(window, WM_REQUEST_COMPLETE, 0, reinterpret_cast<LPARAM>(result));
            }).detach();
        }
        break;
    case WM_CTLCOLORSTATIC: {
        HDC deviceContext = reinterpret_cast<HDC>(wParam);
        HWND control = reinterpret_cast<HWND>(lParam);
            SetTextColor(deviceContext, control == statusOutput ? TP_COLOR_ACCENT : TP_COLOR_MUTED);
            SetBkColor(deviceContext, TP_COLOR_BACKGROUND);
        return reinterpret_cast<LRESULT>(backgroundBrush);
    }
    case WM_CTLCOLOREDIT: {
        HDC deviceContext = reinterpret_cast<HDC>(wParam);
        SetTextColor(deviceContext, TP_COLOR_TEXT);
        SetBkColor(deviceContext, TP_COLOR_INPUT);
        return reinterpret_cast<LRESULT>(inputBrush);
    }
    case WM_CTLCOLORBTN: {
        HDC deviceContext = reinterpret_cast<HDC>(wParam);
        SetTextColor(deviceContext, RGB(10, 35, 34));
        SetBkColor(deviceContext, TP_COLOR_ACCENT);
        return reinterpret_cast<LRESULT>(buttonBrush);
    }
    case WM_DRAWITEM: {
        auto* drawItem = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
        if (drawItem->CtlID == ID_SEND) {
            FillRect(drawItem->hDC, &drawItem->rcItem, buttonBrush);
            SetBkMode(drawItem->hDC, TRANSPARENT);
            SetTextColor(drawItem->hDC, RGB(10, 35, 34));
            DrawTextW(drawItem->hDC, L"Send", -1, &drawItem->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            return TRUE;
        }
        break;
    }
    case WM_REQUEST_COMPLETE: {
        auto* result = reinterpret_cast<RequestResult*>(lParam);
        SetWindowTextW(statusOutput, result->status.c_str());
        SetWindowTextW(responseOutput, (result->headers + L"\r\n" + result->body).c_str());
        EnableWindow(sendButton, TRUE);
        delete result;
        break;
    }
    case WM_DESTROY:
        DeleteObject(uiFont);
        DeleteObject(monoFont);
        DeleteObject(backgroundBrush);
        DeleteObject(panelBrush);
        DeleteObject(inputBrush);
        DeleteObject(buttonBrush);
        PostQuitMessage(0);
        break;
    default:
        return DefWindowProcW(window, message, wParam, lParam);
    }
    return 0;
}
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand) {
    const wchar_t* className = L"testPilotWindow";
    WNDCLASSW windowClass = {};
    windowClass.lpfnWndProc = WindowProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_TESTPILOT));
    windowClass.hbrBackground = CreateSolidBrush(TP_COLOR_BACKGROUND);
    windowClass.lpszClassName = className;
    RegisterClassW(&windowClass);

    HWND window = CreateWindowW(className, L"testPilot  /  API Client", WS_OVERLAPPEDWINDOW,
                                CW_USEDEFAULT, CW_USEDEFAULT, 900, 760, nullptr, nullptr, instance, nullptr);
    ShowWindow(window, showCommand);
    UpdateWindow(window);

    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return static_cast<int>(message.wParam);
}
