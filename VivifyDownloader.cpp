// VivifyDownloader - Windows Bundle Downloader
// Compile with MinGW: g++ VivifyDownloader.cpp -o VivifyDownloader.exe -lole32 -lshell32 -lwinhttp -lcomctl32 -mwindows -static
// Compile with MSVC: cl VivifyDownloader.cpp /EHsc /link ole32.lib shell32.lib winhttp.lib comctl32.lib user32.lib gdi32.lib

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

// Enable Visual Styles
#pragma comment(linker,"\"/manifestdependency:type='win32' \
name='Microsoft.Windows.Common-Controls' version='6.0.0.0' \
processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0600

#include <windows.h>
#include <shobjidl.h>
#include <commctrl.h>
#include <winhttp.h>
#include <string>
#include <fstream>
#include <sstream>

// Define GUIDs manually for MinGW compatibility
#ifdef __MINGW32__
#include <initguid.h>
DEFINE_GUID(CLSID_FileOpenDialog, 0xDC1C5A9C, 0xE88A, 0x4DDE, 0xA5, 0xA1, 0x60, 0xF8, 0x2A, 0x20, 0xAE, 0xF7);
DEFINE_GUID(IID_IFileOpenDialog,  0xD57C7288, 0xD4AD, 0x4768, 0xBE, 0x02, 0x9D, 0x96, 0x95, 0x32, 0xD9, 0x60);
#endif

// Control IDs
#define ID_BROWSE_BTN    101
#define ID_FOLDER_EDIT   102
#define ID_RADIO_2019    103
#define ID_RADIO_2021    104
#define ID_DOWNLOAD_BTN  105
#define ID_STATUS_LABEL  106
#define ID_PROGRESS_BAR  107

// Global handles
HWND g_hWnd = NULL;
HWND g_hFolderEdit = NULL;
HWND g_hRadio2019 = NULL;
HWND g_hRadio2021 = NULL;
HWND g_hStatusLabel = NULL;
HWND g_hProgressBar = NULL;
HFONT g_hFont = NULL;

// Helper: Set status text
void SetStatus(const wchar_t* text) {
    SetWindowTextW(g_hStatusLabel, text);
    UpdateWindow(g_hStatusLabel);
}

// Helper: Get text from edit control
std::wstring GetEditText(HWND hEdit) {
    int len = GetWindowTextLengthW(hEdit);
    if (len == 0) return L"";
    std::wstring text(len + 1, L'\0');
    GetWindowTextW(hEdit, &text[0], len + 1);
    text.resize(len);
    return text;
}

// Convert wstring to string (UTF-8)
std::string WideToUtf8(const std::wstring& wide) {
    if (wide.empty()) return "";
    int size = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string result(size - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, &result[0], size, nullptr, nullptr);
    return result;
}

// Convert string to wstring
std::wstring Utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return L"";
    int size = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
    std::wstring result(size - 1, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, &result[0], size);
    return result;
}

// Show modern folder picker dialog
std::wstring BrowseForFolder(HWND hWndOwner) {
    std::wstring result;

    IFileOpenDialog* pFileOpen = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_ALL,
                                   IID_IFileOpenDialog, reinterpret_cast<void**>(&pFileOpen));

    if (SUCCEEDED(hr)) {
        DWORD dwOptions;
        pFileOpen->GetOptions(&dwOptions);
        pFileOpen->SetOptions(dwOptions | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
        pFileOpen->SetTitle(L"Select Map Folder");

        hr = pFileOpen->Show(hWndOwner);

        if (SUCCEEDED(hr)) {
            IShellItem* pItem = nullptr;
            hr = pFileOpen->GetResult(&pItem);
            if (SUCCEEDED(hr)) {
                PWSTR pszPath = nullptr;
                hr = pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszPath);
                if (SUCCEEDED(hr)) {
                    result = pszPath;
                    CoTaskMemFree(pszPath);
                }
                pItem->Release();
            }
        }
        pFileOpen->Release();
    }

    return result;
}

// Simple JSON value extractor (finds "key":"value" or "key":number)
std::string ExtractJsonValue(const std::string& json, const std::string& key) {
    std::string searchKey = "\"" + key + "\"";
    size_t pos = json.find(searchKey);
    if (pos == std::string::npos) return "";

    pos = json.find(':', pos);
    if (pos == std::string::npos) return "";
    pos++;

    // Skip whitespace
    while (pos < json.length() && (json[pos] == ' ' || json[pos] == '\t')) pos++;

    if (pos >= json.length()) return "";

    if (json[pos] == '"') {
        // String value
        pos++;
        size_t end = json.find('"', pos);
        if (end == std::string::npos) return "";
        return json.substr(pos, end - pos);
    } else {
        // Number value
        size_t end = pos;
        while (end < json.length() && (isdigit(json[end]) || json[end] == '-')) end++;
        return json.substr(pos, end - pos);
    }
}

// Read Info.dat and extract bundle ID
std::string GetBundleId(const std::wstring& folderPath, bool is2019) {
    std::wstring infoPath = folderPath + L"\\Info.dat";

    std::ifstream file(infoPath.c_str(), std::ios::binary);
    if (!file.is_open()) {
        // Try lowercase
        infoPath = folderPath + L"\\info.dat";
        file.open(infoPath.c_str(), std::ios::binary);
        if (!file.is_open()) {
            return "";
        }
    }

    std::stringstream buffer;
    buffer << file.rdbuf();
    std::string content = buffer.str();
    file.close();

    // Find _assetBundle section and extract the right ID
    std::string key = is2019 ? "_windows2019" : "_windows2021";
    return ExtractJsonValue(content, key);
}

// HTTP GET request
std::string HttpGet(const std::wstring& url) {
    std::string result;

    URL_COMPONENTS urlComp = {0};
    urlComp.dwStructSize = sizeof(urlComp);

    wchar_t hostName[256] = {0};
    wchar_t urlPath[1024] = {0};

    urlComp.lpszHostName = hostName;
    urlComp.dwHostNameLength = 256;
    urlComp.lpszUrlPath = urlPath;
    urlComp.dwUrlPathLength = 1024;

    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &urlComp)) {
        return "";
    }

    HINTERNET hSession = WinHttpOpen(L"VivifyDownloader/1.0",
                                      WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                      WINHTTP_NO_PROXY_NAME,
                                      WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return "";

    HINTERNET hConnect = WinHttpConnect(hSession, hostName, urlComp.nPort, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        return "";
    }

    DWORD flags = (urlComp.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", urlPath,
                                             NULL, WINHTTP_NO_REFERER,
                                             WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return "";
    }

    if (WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                           WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
        if (WinHttpReceiveResponse(hRequest, NULL)) {
            DWORD bytesAvailable = 0;
            do {
                bytesAvailable = 0;
                WinHttpQueryDataAvailable(hRequest, &bytesAvailable);
                if (bytesAvailable > 0) {
                    char* buffer = new char[bytesAvailable + 1];
                    DWORD bytesRead = 0;
                    if (WinHttpReadData(hRequest, buffer, bytesAvailable, &bytesRead)) {
                        buffer[bytesRead] = '\0';
                        result.append(buffer, bytesRead);
                    }
                    delete[] buffer;
                }
            } while (bytesAvailable > 0);
        }
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    return result;
}

// Download file with progress
bool DownloadFile(const std::wstring& url, const std::wstring& savePath) {
    URL_COMPONENTS urlComp = {0};
    urlComp.dwStructSize = sizeof(urlComp);

    wchar_t hostName[256] = {0};
    wchar_t urlPath[1024] = {0};

    urlComp.lpszHostName = hostName;
    urlComp.dwHostNameLength = 256;
    urlComp.lpszUrlPath = urlPath;
    urlComp.dwUrlPathLength = 1024;

    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &urlComp)) {
        return false;
    }

    HINTERNET hSession = WinHttpOpen(L"VivifyDownloader/1.0",
                                      WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                      WINHTTP_NO_PROXY_NAME,
                                      WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return false;

    HINTERNET hConnect = WinHttpConnect(hSession, hostName, urlComp.nPort, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        return false;
    }

    DWORD flags = (urlComp.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", urlPath,
                                             NULL, WINHTTP_NO_REFERER,
                                             WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    bool success = false;

    if (WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                           WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
        if (WinHttpReceiveResponse(hRequest, NULL)) {
            // Get content length
            DWORD contentLength = 0;
            DWORD size = sizeof(contentLength);
            WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                               NULL, &contentLength, &size, NULL);

            // Open output file
            HANDLE hFile = CreateFileW(savePath.c_str(), GENERIC_WRITE, 0, NULL,
                                        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            if (hFile != INVALID_HANDLE_VALUE) {
                DWORD totalRead = 0;
                DWORD bytesAvailable = 0;

                SendMessage(g_hProgressBar, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
                SendMessage(g_hProgressBar, PBM_SETPOS, 0, 0);

                do {
                    bytesAvailable = 0;
                    WinHttpQueryDataAvailable(hRequest, &bytesAvailable);
                    if (bytesAvailable > 0) {
                        char* buffer = new char[bytesAvailable];
                        DWORD bytesRead = 0;
                        if (WinHttpReadData(hRequest, buffer, bytesAvailable, &bytesRead)) {
                            DWORD bytesWritten = 0;
                            WriteFile(hFile, buffer, bytesRead, &bytesWritten, NULL);
                            totalRead += bytesRead;

                            // Update progress
                            if (contentLength > 0) {
                                int progress = (int)((totalRead * 100) / contentLength);
                                SendMessage(g_hProgressBar, PBM_SETPOS, progress, 0);
                            }
                        }
                        delete[] buffer;
                    }
                } while (bytesAvailable > 0);

                CloseHandle(hFile);
                success = true;
                SendMessage(g_hProgressBar, PBM_SETPOS, 100, 0);
            }
        }
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    return success;
}

// Main download process
void DoDownload() {
    // Get folder path
    std::wstring folderPath = GetEditText(g_hFolderEdit);
    if (folderPath.empty()) {
        MessageBoxW(g_hWnd, L"Please select a folder first.", L"Error", MB_OK | MB_ICONWARNING);
        return;
    }

    // Get version
    bool is2019 = (SendMessage(g_hRadio2019, BM_GETCHECK, 0, 0) == BST_CHECKED);
    std::wstring versionStr = is2019 ? L"2019" : L"2021";

    SetStatus(L"Reading Info.dat...");

    // Read bundle ID from Info.dat
    std::string bundleId = GetBundleId(folderPath, is2019);
    if (bundleId.empty()) {
        SetStatus(L"Failed to read bundle ID from Info.dat");
        MessageBoxW(g_hWnd, L"Could not find or parse Info.dat in the selected folder.\n\n"
                           L"Make sure the folder contains a valid Info.dat with _assetBundle data.",
                   L"Error", MB_OK | MB_ICONERROR);
        return;
    }

    SetStatus(L"Fetching download URL from API...");

    // Build API URL
    std::wstring apiUrl = L"https://repo.totalbs.dev/api/v1/bundles/" + Utf8ToWide(bundleId);

    // Get API response
    std::string apiResponse = HttpGet(apiUrl);
    if (apiResponse.empty()) {
        SetStatus(L"Failed to fetch from API");
        MessageBoxW(g_hWnd, L"Could not connect to the API server.\n\n"
                           L"Please check your internet connection and try again.",
                   L"Error", MB_OK | MB_ICONERROR);
        return;
    }

    // Extract download URL
    std::string downloadUrl = ExtractJsonValue(apiResponse, "downloadUrl");
    if (downloadUrl.empty()) {
        SetStatus(L"Bundle not found on server");
        MessageBoxW(g_hWnd, L"The bundle was not found on the server.\n\n"
                           L"The bundle ID may not exist in the repository.",
                   L"Error", MB_OK | MB_ICONERROR);
        return;
    }

    SetStatus(L"Downloading bundle...");

    // Build output filename
    std::wstring outputPath = folderPath + L"\\bundleWindows" + versionStr + L".vivify";

    // Download the file
    if (DownloadFile(Utf8ToWide(downloadUrl), outputPath)) {
        SetStatus(L"Download complete!");
        MessageBoxW(g_hWnd, (L"Successfully downloaded to:\n" + outputPath).c_str(),
                   L"Success", MB_OK | MB_ICONINFORMATION);
    } else {
        SetStatus(L"Download failed");
        MessageBoxW(g_hWnd, L"Failed to download the file.\n\n"
                           L"Please try again.",
                   L"Error", MB_OK | MB_ICONERROR);
    }
}

// Window procedure
LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            // Create font
            g_hFont = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                   DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                   CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");

            // Folder selection group
            HWND hGroupFolder = CreateWindowExW(0, L"BUTTON", L"Map Folder",
                WS_VISIBLE | WS_CHILD | BS_GROUPBOX,
                15, 10, 530, 70, hWnd, NULL, NULL, NULL);
            SendMessage(hGroupFolder, WM_SETFONT, (WPARAM)g_hFont, TRUE);

            g_hFolderEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                WS_VISIBLE | WS_CHILD | ES_AUTOHSCROLL | ES_READONLY,
                30, 35, 410, 28, hWnd, (HMENU)ID_FOLDER_EDIT, NULL, NULL);
            SendMessage(g_hFolderEdit, WM_SETFONT, (WPARAM)g_hFont, TRUE);

            HWND hBrowseBtn = CreateWindowExW(0, L"BUTTON", L"Browse...",
                WS_VISIBLE | WS_CHILD | BS_PUSHBUTTON,
                450, 35, 80, 28, hWnd, (HMENU)ID_BROWSE_BTN, NULL, NULL);
            SendMessage(hBrowseBtn, WM_SETFONT, (WPARAM)g_hFont, TRUE);

            // Version selection group
            HWND hGroupVersion = CreateWindowExW(0, L"BUTTON", L"Unity Version",
                WS_VISIBLE | WS_CHILD | BS_GROUPBOX,
                15, 90, 530, 60, hWnd, NULL, NULL, NULL);
            SendMessage(hGroupVersion, WM_SETFONT, (WPARAM)g_hFont, TRUE);

            g_hRadio2019 = CreateWindowExW(0, L"BUTTON", L"2019 (Beat Saber 1.29.1 and below)",
                WS_VISIBLE | WS_CHILD | BS_AUTORADIOBUTTON | WS_GROUP,
                30, 115, 280, 24, hWnd, (HMENU)ID_RADIO_2019, NULL, NULL);
            SendMessage(g_hRadio2019, WM_SETFONT, (WPARAM)g_hFont, TRUE);

            g_hRadio2021 = CreateWindowExW(0, L"BUTTON", L"2021 (Beat Saber 1.31.0+)",
                WS_VISIBLE | WS_CHILD | BS_AUTORADIOBUTTON,
                320, 115, 220, 24, hWnd, (HMENU)ID_RADIO_2021, NULL, NULL);
            SendMessage(g_hRadio2021, WM_SETFONT, (WPARAM)g_hFont, TRUE);

            // Default to 2021
            SendMessage(g_hRadio2021, BM_SETCHECK, BST_CHECKED, 0);

            // Progress bar
            g_hProgressBar = CreateWindowExW(0, PROGRESS_CLASSW, NULL,
                WS_VISIBLE | WS_CHILD | PBS_SMOOTH,
                15, 165, 530, 20, hWnd, (HMENU)ID_PROGRESS_BAR, NULL, NULL);

            // Status label
            g_hStatusLabel = CreateWindowExW(0, L"STATIC", L"Ready",
                WS_VISIBLE | WS_CHILD | SS_LEFT,
                15, 195, 400, 20, hWnd, (HMENU)ID_STATUS_LABEL, NULL, NULL);
            SendMessage(g_hStatusLabel, WM_SETFONT, (WPARAM)g_hFont, TRUE);

            // Download button
            HWND hDownloadBtn = CreateWindowExW(0, L"BUTTON", L"Download Bundle",
                WS_VISIBLE | WS_CHILD | BS_PUSHBUTTON | BS_DEFPUSHBUTTON,
                400, 190, 145, 32, hWnd, (HMENU)ID_DOWNLOAD_BTN, NULL, NULL);
            SendMessage(hDownloadBtn, WM_SETFONT, (WPARAM)g_hFont, TRUE);

            return 0;
        }

        case WM_COMMAND: {
            switch (LOWORD(wParam)) {
                case ID_BROWSE_BTN: {
                    std::wstring folder = BrowseForFolder(hWnd);
                    if (!folder.empty()) {
                        SetWindowTextW(g_hFolderEdit, folder.c_str());
                    }
                    break;
                }
                case ID_DOWNLOAD_BTN: {
                    DoDownload();
                    break;
                }
            }
            return 0;
        }

        case WM_DESTROY: {
            if (g_hFont) DeleteObject(g_hFont);
            PostQuitMessage(0);
            return 0;
        }

        case WM_CTLCOLORSTATIC: {
            HDC hdc = (HDC)wParam;
            SetBkMode(hdc, TRANSPARENT);
            return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
        }
    }

    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {
    // Initialize COM
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    // Initialize common controls
    INITCOMMONCONTROLSEX icex;
    icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
    icex.dwICC = ICC_STANDARD_CLASSES | ICC_PROGRESS_CLASS;
    InitCommonControlsEx(&icex);

    // Register window class
    WNDCLASSEXW wc = {0};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"VivifyDownloaderClass";
    wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    wc.hIconSm = LoadIcon(NULL, IDI_APPLICATION);

    if (!RegisterClassExW(&wc)) {
        MessageBoxW(NULL, L"Failed to register window class.", L"Error", MB_OK | MB_ICONERROR);
        return 1;
    }

    // Calculate window size for centered position
    int windowWidth = 575;
    int windowHeight = 270;
    int screenWidth = GetSystemMetrics(SM_CXSCREEN);
    int screenHeight = GetSystemMetrics(SM_CYSCREEN);
    int x = (screenWidth - windowWidth) / 2;
    int y = (screenHeight - windowHeight) / 2;

    // Create window
    g_hWnd = CreateWindowExW(
        0,
        L"VivifyDownloaderClass",
        L"Vivify Bundle Downloader",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        x, y, windowWidth, windowHeight,
        NULL, NULL, hInstance, NULL
    );

    if (!g_hWnd) {
        MessageBoxW(NULL, L"Failed to create window.", L"Error", MB_OK | MB_ICONERROR);
        return 1;
    }

    ShowWindow(g_hWnd, nCmdShow);
    UpdateWindow(g_hWnd);

    // Message loop
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    CoUninitialize();

    return (int)msg.wParam;
}
