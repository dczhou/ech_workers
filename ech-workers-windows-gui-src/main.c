#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Unique name for Mutex
#define SINGLE_INSTANCE_MUTEX_NAME "ECHWorkersClient_Mutex_Unique_ID"

// 图标资源 ID
#define IDI_APP_ICON 101 

// 声明 DPI 感知函数
typedef BOOL (WINAPI *SetProcessDPIAwareFunc)(void);

// 版本信息
#define APP_VERSION "1.7"
#define APP_TITLE "ECH Workers 客户端 v" APP_VERSION

// 缓冲区大小定义
#define MAX_URL_LEN 8192
#define MAX_SMALL_LEN 2048
#define MAX_CMD_LEN 32768
#define MAX_NAME_LEN 256

// 服务器配置限制
#define MAX_SERVERS 50

// 消息定义
#define WM_TRAYICON (WM_USER + 1)
#define WM_APPEND_LOG (WM_USER + 2) 
#define WM_SHOW_TEST_RESULT (WM_USER + 3)

// 托盘菜单ID
#define ID_TRAY_ICON 9001
#define ID_TRAY_OPEN 9002
#define ID_TRAY_EXIT 9003

// 输入对话框控件ID
#define ID_INPUT_EDIT 2001
#define ID_INPUT_OK 2002
#define ID_INPUT_CANCEL 2003

// 字体与绘图对象
HFONT hFontUI = NULL;    
HFONT hFontLog = NULL;   
HBRUSH hBrushLog = NULL;

// DPI 感知
int g_dpi = 96;
int g_scale = 100;

// 缩放函数
int Scale(int x) {
    return (x * g_scale) / 100;
}

// 窗口控件ID定义
#define ID_SERVER_COMBO     1000
#define ID_SERVER_ADD       1001
#define ID_SERVER_DELETE    1002
#define ID_SERVER_RENAME    1003
#define ID_SERVER_EDIT      1004
#define ID_LISTEN_EDIT      1005
#define ID_TOKEN_EDIT       1006
#define ID_IP_EDIT          1007
#define ID_DNS_EDIT         1008
#define ID_ECH_EDIT         1009
#define ID_PYIP_EDIT        1010
#define ID_START_BTN        1013
#define ID_STOP_BTN         1014
#define ID_CLEAR_LOG_BTN    1015
#define ID_LOG_EDIT         1016
#define ID_AUTOSTART_CHECK  1018
#define ID_SERVER_TEST      1019
#define ID_SERVER_BATCH_TEST 1020
#define ID_TEST_RESULT_EDIT 2020
#define ID_TEST_RESULT_OK   2021
#define ID_BATCH_EDIT       2030
#define ID_BATCH_OK         2031
#define ID_BATCH_CANCEL     2032

// 全局变量
HWND hMainWindow;
HWND hServerCombo;
HWND hServerEdit, hListenEdit, hTokenEdit, hIpEdit, hDnsEdit, hEchEdit, hPyipEdit;
HWND hStartBtn, hStopBtn, hLogEdit;
HWND hTestBtn = NULL;
HWND hBatchTestBtn = NULL;
volatile BOOL g_testing = FALSE;
HWND hAutoStartCheck;
PROCESS_INFORMATION processInfo;
HANDLE hLogPipe = NULL;
HANDLE hLogThread = NULL;
BOOL isProcessRunning = FALSE;
NOTIFYICONDATA nid;
BOOL g_isAutoStart = FALSE;

// 程序所在目录（全局缓存）
char g_exeDir[MAX_PATH] = {0};

// 配置结构体
typedef struct {
    char name[MAX_NAME_LEN];
    char dns[MAX_SMALL_LEN];     
    char ech[MAX_SMALL_LEN];     
    char server[MAX_URL_LEN];    
    char ip[MAX_SMALL_LEN];      
    char listen[MAX_SMALL_LEN];  
    char token[MAX_URL_LEN];
    char pyip[MAX_SMALL_LEN];    // 反代 IP（ProxyIP，可选）
} ServerConfig;

// 全局服务器配置数组
ServerConfig servers[MAX_SERVERS];
int serverCount = 0;
int currentServerIndex = 0;
BOOL g_autoStartEnabled = FALSE;

// 输入对话框数据
typedef struct {
    char* buffer;
    int bufferSize;
    const char* prompt;
    BOOL result;
} InputDialogData;

// 函数声明
LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
LRESULT CALLBACK InputDialogProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
void CreateControls(HWND hwnd);
void StartProcess();
void StopProcess();
void AppendLog(const char* text);
void AppendLogAsync(const char* text);
DWORD WINAPI LogReaderThread(LPVOID lpParam);
void SaveConfig();
void LoadConfig();
void GetControlValues();
void SetControlValues();
void InitTrayIcon(HWND hwnd);
void ShowTrayIcon();
void RemoveTrayIcon();

// 路径相关函数
void InitExeDir();
void GetConfigFilePath(char* path, int maxLen);

// 服务器管理函数
void InitDefaultServer();
void RefreshServerCombo();
void SwitchServer(int index);
void AddNewServer();
void DeleteCurrentServer();
void RenameCurrentServer();
ServerConfig* GetCurrentServer();
BOOL ShowInputDialog(HWND parent, const char* title, const char* prompt, char* buffer, int bufferSize);
void TestAllServers();
DWORD WINAPI TestAllServersThread(LPVOID lpParam);
void ShowTestResultDialog(const char* text);
LRESULT CALLBACK TestResultDialogProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
LRESULT CALLBACK BatchIpDialogProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
BOOL ShowBatchIpDialog(HWND parent, char* buffer, int bufferSize);
void BatchTestIPs();
DWORD WINAPI BatchTestThread(LPVOID lpParam);

// 开机启动相关函数
BOOL IsRunAsAdministrator();
BOOL SetAutoStart(BOOL enable);
BOOL IsAutoStartEnabled();
void UpdateAutoStartCheckbox();

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {
    (void)hPrevInstance;
    
    // 初始化程序所在目录
    InitExeDir();
    
    // 解析命令行参数
    if (lpCmdLine && strstr(lpCmdLine, "-autostart")) {
        g_isAutoStart = TRUE;
    }
    
    // --- 单实例检查开始 ---
    HANDLE hMutex = CreateMutex(NULL, TRUE, SINGLE_INSTANCE_MUTEX_NAME);

    if (hMutex != NULL && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND hExistingWnd = FindWindow("ECHWorkersClient", NULL); 
        if (hExistingWnd) {
            PostMessage(hExistingWnd, WM_TRAYICON, ID_TRAY_ICON, WM_LBUTTONUP);
        }
        CloseHandle(hMutex);
        return 0; 
    }
    
    HMODULE hUser32 = LoadLibrary("user32.dll");
    if (hUser32) {
        SetProcessDPIAwareFunc setDPIAware = (SetProcessDPIAwareFunc)(void*)GetProcAddress(hUser32, "SetProcessDPIAware");
        if (setDPIAware) setDPIAware();
        FreeLibrary(hUser32);
    }
    
    HDC hdc = GetDC(NULL);
    g_dpi = GetDeviceCaps(hdc, LOGPIXELSX);
    g_scale = (g_dpi * 100) / 96;
    ReleaseDC(NULL, hdc);
    
    INITCOMMONCONTROLSEX icex;
    icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
    icex.dwICC = ICC_WIN95_CLASSES | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icex);

    hFontUI = CreateFont(Scale(19), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, 
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, 
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Microsoft YaHei UI");

    hFontLog = CreateFont(Scale(16), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, 
        ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, 
        CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, "Consolas");

    hBrushLog = CreateSolidBrush(RGB(255, 255, 255));

    WNDCLASS wc = {0};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = "ECHWorkersClient";
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1); 
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    
    wc.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_APP_ICON));
    if (!wc.hIcon) wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);

    if (!RegisterClass(&wc)) return 1;

    // 注册输入对话框窗口类
    WNDCLASS wcInput = {0};
    wcInput.lpfnWndProc = InputDialogProc;
    wcInput.hInstance = hInstance;
    wcInput.lpszClassName = "InputDialog";
    wcInput.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wcInput.hCursor = LoadCursor(NULL, IDC_ARROW);
    wcInput.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    RegisterClass(&wcInput);

    // 注册测速结果对话框窗口类
    WNDCLASS wcTest = {0};
    wcTest.lpfnWndProc = TestResultDialogProc;
    wcTest.hInstance = hInstance;
    wcTest.lpszClassName = "TestResultDialog";
    wcTest.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wcTest.hCursor = LoadCursor(NULL, IDC_ARROW);
    wcTest.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    RegisterClass(&wcTest);

    // 注册批量 IP 输入对话框窗口类
    WNDCLASS wcBatch = {0};
    wcBatch.lpfnWndProc = BatchIpDialogProc;
    wcBatch.hInstance = hInstance;
    wcBatch.lpszClassName = "BatchIpDialog";
    wcBatch.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wcBatch.hCursor = LoadCursor(NULL, IDC_ARROW);
    wcBatch.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    RegisterClass(&wcBatch);

    int winWidth = Scale(900);
    int winHeight = Scale(750);
    int screenW = GetSystemMetrics(SM_CXSCREEN);
    int screenH = GetSystemMetrics(SM_CYSCREEN);

    DWORD winStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;

    hMainWindow = CreateWindowEx(
        0, "ECHWorkersClient", APP_TITLE, 
        winStyle,
        (screenW - winWidth) / 2, (screenH - winHeight) / 2, 
        winWidth, winHeight,
        NULL, NULL, hInstance, NULL
    );

    if (!hMainWindow) return 1;

    InitTrayIcon(hMainWindow);
    ShowTrayIcon();

    // 如果是开机自动启动，启动时隐藏窗口
    if (g_isAutoStart) {
        ShowWindow(hMainWindow, SW_HIDE);
    } else {
        ShowWindow(hMainWindow, nCmdShow);
    }
    
    UpdateWindow(hMainWindow);

    MSG msg;
    while (GetMessage(&msg, NULL, 0, 0)) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_TAB) {
            IsDialogMessage(hMainWindow, &msg);
        } else {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
    }
    
    CloseHandle(hMutex); 

    return (int)msg.wParam;
}

// ========== 路径相关函数 ==========

void InitExeDir() {
    GetModuleFileName(NULL, g_exeDir, MAX_PATH);
    char* lastSlash = strrchr(g_exeDir, '\\');
    if (lastSlash) {
        *(lastSlash + 1) = 0; // 保留最后的反斜杠
    }
}

void GetConfigFilePath(char* path, int maxLen) {
    snprintf(path, maxLen, "%sconfig.ini", g_exeDir);
}

// ========== 开机启动相关函数实现 ==========

BOOL IsRunAsAdministrator() {
    BOOL isAdmin = FALSE;
    PSID administratorsGroup = NULL;
    SID_IDENTIFIER_AUTHORITY ntAuthority = SECURITY_NT_AUTHORITY;
    
    if (AllocateAndInitializeSid(&ntAuthority, 2, SECURITY_BUILTIN_DOMAIN_RID,
        DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &administratorsGroup)) {
        CheckTokenMembership(NULL, administratorsGroup, &isAdmin);
        FreeSid(administratorsGroup);
    }
    
    return isAdmin;
}

BOOL SetAutoStart(BOOL enable) {
    HKEY hKey;
    const char* keyPath = "Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    const char* valueName = "ECHWorkersClient";
    LONG result;
    
    result = RegOpenKeyEx(HKEY_LOCAL_MACHINE, keyPath, 0, KEY_WRITE, &hKey);
    
    if (result != ERROR_SUCCESS) {
        return FALSE;
    }
    
    if (enable) {
        char exePath[MAX_PATH];
        char cmdLine[MAX_PATH + 20];
        
        GetModuleFileName(NULL, exePath, MAX_PATH);
        snprintf(cmdLine, sizeof(cmdLine), "\"%s\" -autostart", exePath);
        
        result = RegSetValueEx(hKey, valueName, 0, REG_SZ, 
            (BYTE*)cmdLine, (DWORD)(strlen(cmdLine) + 1));
    } else {
        result = RegDeleteValue(hKey, valueName);
    }
    
    RegCloseKey(hKey);
    
    return (result == ERROR_SUCCESS);
}

BOOL IsAutoStartEnabled() {
    HKEY hKey;
    const char* keyPath = "Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    const char* valueName = "ECHWorkersClient";
    LONG result;
    BOOL enabled = FALSE;
    
    result = RegOpenKeyEx(HKEY_LOCAL_MACHINE, keyPath, 0, KEY_READ, &hKey);
    
    if (result == ERROR_SUCCESS) {
        char value[MAX_PATH];
        DWORD valueSize = sizeof(value);
        DWORD type;
        
        result = RegQueryValueEx(hKey, valueName, NULL, &type, (BYTE*)value, &valueSize);
        
        if (result == ERROR_SUCCESS && type == REG_SZ) {
            enabled = TRUE;
        }
        
        RegCloseKey(hKey);
    }
    
    return enabled;
}

void UpdateAutoStartCheckbox() {
    if (hAutoStartCheck) {
        BOOL enabled = IsAutoStartEnabled();
        SendMessage(hAutoStartCheck, BM_SETCHECK, enabled ? BST_CHECKED : BST_UNCHECKED, 0);
        g_autoStartEnabled = enabled;
    }
}

// ========== 输入对话框实现 ==========
LRESULT CALLBACK InputDialogProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    static InputDialogData* pData = NULL;

    switch (uMsg) {
        case WM_CREATE: {
            CREATESTRUCT* cs = (CREATESTRUCT*)lParam;
            pData = (InputDialogData*)cs->lpCreateParams;
            SetWindowLongPtr(hwnd, GWLP_USERDATA, (LONG_PTR)pData);
            
            int dlgW = Scale(400);
            int dlgH = Scale(160);
            int margin = Scale(20);
            int btnW = Scale(80);
            int btnH = Scale(30);
            int editH = Scale(26);
            
            HWND hPrompt = CreateWindow("STATIC", pData->prompt, 
                WS_VISIBLE | WS_CHILD | SS_LEFT,
                margin, margin, dlgW - margin * 2, Scale(20),
                hwnd, NULL, NULL, NULL);
            SendMessage(hPrompt, WM_SETFONT, (WPARAM)hFontUI, TRUE);
            
            HWND hEdit = CreateWindow("EDIT", pData->buffer,
                WS_VISIBLE | WS_CHILD | WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL,
                margin, margin + Scale(30), dlgW - margin * 2, editH,
                hwnd, (HMENU)ID_INPUT_EDIT, NULL, NULL);
            SendMessage(hEdit, WM_SETFONT, (WPARAM)hFontUI, TRUE);
            SendMessage(hEdit, EM_SETLIMITTEXT, pData->bufferSize - 1, 0);
            SendMessage(hEdit, EM_SETSEL, 0, -1);
            
            HWND hOK = CreateWindow("BUTTON", "确定",
                WS_VISIBLE | WS_CHILD | WS_TABSTOP | BS_DEFPUSHBUTTON,
                dlgW - margin - btnW * 2 - Scale(10), dlgH - margin - btnH - Scale(10),
                btnW, btnH,
                hwnd, (HMENU)ID_INPUT_OK, NULL, NULL);
            SendMessage(hOK, WM_SETFONT, (WPARAM)hFontUI, TRUE);
            
            HWND hCancel = CreateWindow("BUTTON", "取消",
                WS_VISIBLE | WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON,
                dlgW - margin - btnW, dlgH - margin - btnH - Scale(10),
                btnW, btnH,
                hwnd, (HMENU)ID_INPUT_CANCEL, NULL, NULL);
            SendMessage(hCancel, WM_SETFONT, (WPARAM)hFontUI, TRUE);
            
            SetFocus(hEdit);
            return 0;
        }

        case WM_COMMAND:
            pData = (InputDialogData*)GetWindowLongPtr(hwnd, GWLP_USERDATA);
            
            switch (LOWORD(wParam)) {
                case ID_INPUT_OK: {
                    HWND hEdit = GetDlgItem(hwnd, ID_INPUT_EDIT);
                    GetWindowText(hEdit, pData->buffer, pData->bufferSize);
                    
                    char* start = pData->buffer;
                    while (*start == ' ' || *start == '\t') start++;
                    char* end = start + strlen(start) - 1;
                    while (end > start && (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n')) end--;
                    *(end + 1) = 0;
                    memmove(pData->buffer, start, strlen(start) + 1);
                    
                    if (strlen(pData->buffer) == 0) {
                        MessageBox(hwnd, "名称不能为空！", "提示", MB_OK | MB_ICONWARNING);
                        SetFocus(hEdit);
                        return 0;
                    }
                    
                    pData->result = TRUE;
                    DestroyWindow(hwnd);
                    return 0;
                }
                
                case ID_INPUT_CANCEL:
                    pData->result = FALSE;
                    DestroyWindow(hwnd);
                    return 0;
            }
            break;

        case WM_CLOSE:
            pData = (InputDialogData*)GetWindowLongPtr(hwnd, GWLP_USERDATA);
            if (pData) pData->result = FALSE;
            DestroyWindow(hwnd);
            return 0;
    }
    
    return DefWindowProc(hwnd, uMsg, wParam, lParam);
}

BOOL ShowInputDialog(HWND parent, const char* title, const char* prompt, char* buffer, int bufferSize) {
    InputDialogData data;
    data.buffer = buffer;
    data.bufferSize = bufferSize;
    data.prompt = prompt;
    data.result = FALSE;
    
    int dlgW = Scale(400);
    int dlgH = Scale(160);
    
    RECT parentRect;
    GetWindowRect(parent, &parentRect);
    int x = parentRect.left + (parentRect.right - parentRect.left - dlgW) / 2;
    int y = parentRect.top + (parentRect.bottom - parentRect.top - dlgH) / 2;
    
    HWND hDlg = CreateWindowEx(
        WS_EX_DLGMODALFRAME | WS_EX_TOPMOST,
        "InputDialog",
        title,
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        x, y, dlgW, dlgH,
        parent,
        NULL,
        GetModuleHandle(NULL),
        &data
    );
    
    if (!hDlg) return FALSE;
    
    ShowWindow(hDlg, SW_SHOW);
    UpdateWindow(hDlg);
    
    EnableWindow(parent, FALSE);
    
    MSG msg;
    while (IsWindow(hDlg) && GetMessage(&msg, NULL, 0, 0)) {
        if (msg.message == WM_KEYDOWN) {
            if (msg.wParam == VK_RETURN) {
                PostMessage(hDlg, WM_COMMAND, ID_INPUT_OK, 0);
                continue;
            } else if (msg.wParam == VK_ESCAPE) {
                PostMessage(hDlg, WM_COMMAND, ID_INPUT_CANCEL, 0);
                continue;
            }
        }
        
        if (!IsDialogMessage(hDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
    }
    
    EnableWindow(parent, TRUE);
    SetForegroundWindow(parent);
    SetActiveWindow(parent);
    
    return data.result;
}

void InitTrayIcon(HWND hwnd) {
    memset(&nid, 0, sizeof(NOTIFYICONDATA));
    nid.cbSize = sizeof(NOTIFYICONDATA);
    nid.hWnd = hwnd;
    nid.uID = ID_TRAY_ICON;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_TRAYICON;
    nid.hIcon = LoadIcon(GetModuleHandle(NULL), MAKEINTRESOURCE(IDI_APP_ICON));
    if (!nid.hIcon) nid.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    strcpy(nid.szTip, APP_TITLE);
}

void ShowTrayIcon() {
    Shell_NotifyIcon(NIM_ADD, &nid);
}

void RemoveTrayIcon() {
    Shell_NotifyIcon(NIM_DELETE, &nid);
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
        case WM_CREATE:
            CreateControls(hwnd);
            LoadConfig();
            if (serverCount == 0) InitDefaultServer();
            RefreshServerCombo();
            SetControlValues();
            UpdateAutoStartCheckbox();
            
            // 如果是开机自动启动，延迟1秒后自动开始连接
            if (g_isAutoStart) {
                SetTimer(hwnd, 1, 1000, NULL);
            }
            break;

        case WM_TIMER:
            if (wParam == 1) {
                KillTimer(hwnd, 1);
                // 自动启动代理
                if (!isProcessRunning) {
                    GetControlValues();
                    ServerConfig* cfg = GetCurrentServer();
                    if (strlen(cfg->server) > 0 && strlen(cfg->listen) > 0) {
                        StartProcess();
                        AppendLog("[系统] 开机自动启动代理\r\n");
                    }
                }
            }
            break;

        case WM_SYSCOMMAND:
            return DefWindowProc(hwnd, uMsg, wParam, lParam);

        case WM_TRAYICON:
            if (lParam == WM_LBUTTONUP) {
                if (!IsWindowVisible(hwnd)) {
                    ShowWindow(hwnd, SW_RESTORE);
                }
                SetForegroundWindow(hwnd);
                SetActiveWindow(hwnd);
            } 
            else if (lParam == WM_RBUTTONUP) {
                POINT pt;
                GetCursorPos(&pt);
                HMENU hMenu = CreatePopupMenu();
                if (hMenu) {
                    AppendMenu(hMenu, MF_STRING, ID_TRAY_OPEN, "打开界面");
                    AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);
                    AppendMenu(hMenu, MF_STRING, ID_TRAY_EXIT, "退出程序");
                    SetForegroundWindow(hwnd); 
                    TrackPopupMenu(hMenu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, NULL);
                    PostMessage(hwnd, WM_NULL, 0, 0);
                    DestroyMenu(hMenu);
                }
            }
            break;

        case WM_APPEND_LOG: {
            char* logText = (char*)lParam;
            if (logText) {
                AppendLog(logText);
                free(logText);
            }
            break;
        }

        case WM_SHOW_TEST_RESULT: {
            char* resultText = (char*)lParam;
            g_testing = FALSE;
            if (hTestBtn) EnableWindow(hTestBtn, TRUE);
            if (hBatchTestBtn) EnableWindow(hBatchTestBtn, TRUE);
            if (resultText) {
                ShowTestResultDialog(resultText);
                free(resultText);
            }
            break;
        }

        case WM_CTLCOLORSTATIC: {
            HDC hdcStatic = (HDC)wParam;
            HWND hCtrl = (HWND)lParam;
            int ctrlId = GetDlgCtrlID(hCtrl);
            if (ctrlId == ID_LOG_EDIT) {
                SetBkColor(hdcStatic, RGB(255, 255, 255)); 
                SetBkMode(hdcStatic, OPAQUE);              
                return (LRESULT)hBrushLog;                 
            }
            SetBkMode(hdcStatic, TRANSPARENT);             
            return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
        }

        case WM_COMMAND:
            switch (LOWORD(wParam)) {
                case ID_TRAY_OPEN:
                    ShowWindow(hwnd, SW_RESTORE);
                    SetForegroundWindow(hwnd);
                    SetActiveWindow(hwnd);
                    break;
                
                case ID_TRAY_EXIT:
                    if (isProcessRunning) StopProcess();
                    GetControlValues();
                    SaveConfig();
                    RemoveTrayIcon();
                    DestroyWindow(hwnd);
                    break;

                case ID_AUTOSTART_CHECK: {
                    BOOL checked = (SendMessage(hAutoStartCheck, BM_GETCHECK, 0, 0) == BST_CHECKED);
                    
                    if (!IsRunAsAdministrator()) {
                        SendMessage(hAutoStartCheck, BM_SETCHECK, 
                            g_autoStartEnabled ? BST_CHECKED : BST_UNCHECKED, 0);
                        
                        MessageBox(hwnd, 
                            "设置开机启动需要管理员权限。\n\n"
                            "请关闭程序，右键选择\"以管理员身份运行\"后重试。",
                            "需要管理员权限", 
                            MB_OK | MB_ICONWARNING);
                        break;
                    }
                    
                    if (SetAutoStart(checked)) {
                        g_autoStartEnabled = checked;
                        if (checked) {
                            AppendLog("[系统] 已设置开机启动\r\n");
                        } else {
                            AppendLog("[系统] 已取消开机启动\r\n");
                        }
                    } else {
                        SendMessage(hAutoStartCheck, BM_SETCHECK, 
                            g_autoStartEnabled ? BST_CHECKED : BST_UNCHECKED, 0);
                        MessageBox(hwnd, "设置开机启动失败，请确保以管理员权限运行", 
                            "错误", MB_OK | MB_ICONERROR);
                    }
                    break;
                }

                case ID_SERVER_COMBO:
                    if (HIWORD(wParam) == CBN_SELCHANGE) {
                        if (!isProcessRunning) {
                            GetControlValues();
                            int newIndex = (int)SendMessage(hServerCombo, CB_GETCURSEL, 0, 0);
                            if (newIndex != CB_ERR) {
                                SwitchServer(newIndex);
                            }
                        } else {
                            SendMessage(hServerCombo, CB_SETCURSEL, currentServerIndex, 0);
                            MessageBox(hwnd, "请先停止当前连接后再切换服务器", "提示", MB_OK | MB_ICONWARNING);
                        }
                    }
                    break;

                case ID_SERVER_ADD:
                    if (!isProcessRunning) {
                        AddNewServer();
                    } else {
                        MessageBox(hwnd, "请先停止当前连接", "提示", MB_OK | MB_ICONWARNING);
                    }
                    break;

                case ID_SERVER_DELETE:
                    if (!isProcessRunning) {
                        DeleteCurrentServer();
                    } else {
                        MessageBox(hwnd, "请先停止当前连接", "提示", MB_OK | MB_ICONWARNING);
                    }
                    break;

                case ID_SERVER_RENAME:
                    if (!isProcessRunning) {
                        RenameCurrentServer();
                    } else {
                        MessageBox(hwnd, "请先停止当前连接", "提示", MB_OK | MB_ICONWARNING);
                    }
                    break;

                case ID_SERVER_TEST:
                    TestAllServers();
                    break;

                case ID_SERVER_BATCH_TEST:
                    BatchTestIPs();
                    break;

                case ID_START_BTN:
                    if (!isProcessRunning) {
                        GetControlValues();
                        ServerConfig* cfg = GetCurrentServer();
                        if (strlen(cfg->server) == 0) {
                            MessageBox(hwnd, "请输入服务地址 (wss://...)", "提示", MB_OK | MB_ICONWARNING);
                            SetFocus(hServerEdit);
                            break;
                        }
                        if (strlen(cfg->listen) == 0) {
                            MessageBox(hwnd, "请输入监听地址 (127.0.0.1:...)", "提示", MB_OK | MB_ICONWARNING);
                            SetFocus(hListenEdit);
                            break;
                        }
                        SaveConfig();
                        StartProcess();
                    }
                    break;

                case ID_STOP_BTN:
                    if (isProcessRunning) StopProcess();
                    break;

                case ID_CLEAR_LOG_BTN:
                    SetWindowText(hLogEdit, "");
                    break;
            }
            break;

        case WM_CLOSE:
            ShowWindow(hwnd, SW_HIDE);
            return 0;

        case WM_DESTROY:
            RemoveTrayIcon();
            if (hFontUI) DeleteObject(hFontUI);
            if (hFontLog) DeleteObject(hFontLog);
            if (hBrushLog) DeleteObject(hBrushLog);
            PostQuitMessage(0);
            break;

        default:
            return DefWindowProc(hwnd, uMsg, wParam, lParam);
    }
    return 0;
}

void CreateLabelAndEdit(HWND parent, const char* labelText, int x, int y, int w, int h, int editId, HWND* outEdit, BOOL numberOnly) {
    HWND hStatic = CreateWindow("STATIC", labelText, WS_VISIBLE | WS_CHILD | SS_LEFT, 
        x, y + Scale(3), Scale(100), Scale(20), parent, NULL, NULL, NULL);
    SendMessage(hStatic, WM_SETFONT, (WPARAM)hFontUI, TRUE);

    DWORD style = WS_VISIBLE | WS_CHILD | WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL;
    if (numberOnly) style |= ES_NUMBER | ES_CENTER;

    *outEdit = CreateWindow("EDIT", "", style, 
        x + Scale(110), y, w - Scale(110), h, parent, (HMENU)(intptr_t)editId, NULL, NULL);
    SendMessage(*outEdit, WM_SETFONT, (WPARAM)hFontUI, TRUE);
    SendMessage(*outEdit, EM_SETLIMITTEXT, (editId == ID_SERVER_EDIT || editId == ID_TOKEN_EDIT) ? MAX_URL_LEN : MAX_SMALL_LEN, 0);
}

void CreateControls(HWND hwnd) {
    RECT rect;
    GetClientRect(hwnd, &rect);
    int winW = rect.right;
    int margin = Scale(20);
    int groupW = winW - (margin * 2);
    int lineHeight = Scale(30);
    int lineGap = Scale(10);
    int editH = Scale(26);
    int curY = margin;

    // ========== 服务器管理区域 ==========
    int serverMgrH = Scale(70);
    HWND hGroupServer = CreateWindow("BUTTON", "服务器管理", WS_VISIBLE | WS_CHILD | BS_GROUPBOX,
        margin, curY, groupW, serverMgrH, hwnd, NULL, NULL, NULL);
    SendMessage(hGroupServer, WM_SETFONT, (WPARAM)hFontUI, TRUE);

    int innerY = curY + Scale(25);
    int innerX = margin + Scale(15);

    HWND hLblServer = CreateWindow("STATIC", "选择服务器:", WS_VISIBLE | WS_CHILD, 
        innerX, innerY + Scale(3), Scale(100), Scale(20), hwnd, NULL, NULL, NULL);
    SendMessage(hLblServer, WM_SETFONT, (WPARAM)hFontUI, TRUE);

    hServerCombo = CreateWindow("COMBOBOX", "", 
        WS_VISIBLE | WS_CHILD | WS_TABSTOP | CBS_DROPDOWNLIST | CBS_HASSTRINGS | WS_VSCROLL,
        innerX + Scale(110), innerY, Scale(260), Scale(200), 
        hwnd, (HMENU)ID_SERVER_COMBO, NULL, NULL);
    SendMessage(hServerCombo, WM_SETFONT, (WPARAM)hFontUI, TRUE);

    int btnX = innerX + Scale(110) + Scale(270);
    int btnW = Scale(70);
    int btnH = Scale(26);
    int btnGap = Scale(8);

    HWND hBtnAdd = CreateWindow("BUTTON", "新增", WS_VISIBLE | WS_CHILD | BS_PUSHBUTTON,
        btnX, innerY, btnW, btnH, hwnd, (HMENU)ID_SERVER_ADD, NULL, NULL);
    SendMessage(hBtnAdd, WM_SETFONT, (WPARAM)hFontUI, TRUE);

    HWND hBtnRename = CreateWindow("BUTTON", "重命名", WS_VISIBLE | WS_CHILD | BS_PUSHBUTTON,
        btnX + btnW + btnGap, innerY, btnW, btnH, hwnd, (HMENU)ID_SERVER_RENAME, NULL, NULL);
    SendMessage(hBtnRename, WM_SETFONT, (WPARAM)hFontUI, TRUE);

    HWND hBtnDelete = CreateWindow("BUTTON", "删除", WS_VISIBLE | WS_CHILD | BS_PUSHBUTTON,
        btnX + (btnW + btnGap) * 2, innerY, btnW, btnH, hwnd, (HMENU)ID_SERVER_DELETE, NULL, NULL);
    SendMessage(hBtnDelete, WM_SETFONT, (WPARAM)hFontUI, TRUE);

    // 测试所有服务器的访问速度（在「删除」右侧）
    hTestBtn = CreateWindow("BUTTON", "测试", WS_VISIBLE | WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON,
        btnX + (btnW + btnGap) * 3, innerY, btnW, btnH, hwnd, (HMENU)ID_SERVER_TEST, NULL, NULL);
    SendMessage(hTestBtn, WM_SETFONT, (WPARAM)hFontUI, TRUE);

    // 批量测试多个服务端 IP 访问 YouTube 的速度与地区代码
    hBatchTestBtn = CreateWindow("BUTTON", "批量测试", WS_VISIBLE | WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON,
        btnX + (btnW + btnGap) * 4, innerY, Scale(82), btnH, hwnd, (HMENU)ID_SERVER_BATCH_TEST, NULL, NULL);
    SendMessage(hBatchTestBtn, WM_SETFONT, (WPARAM)hFontUI, TRUE);

    curY += serverMgrH + Scale(15);

    // ========== 核心配置 ==========
    int group1H = Scale(110);
    HWND hGroup1 = CreateWindow("BUTTON", "核心配置", WS_VISIBLE | WS_CHILD | BS_GROUPBOX,
        margin, curY, groupW, group1H, hwnd, NULL, NULL, NULL);
    SendMessage(hGroup1, WM_SETFONT, (WPARAM)hFontUI, TRUE);
    
    innerY = curY + Scale(25);
    
    int midGap = Scale(20); 
    int halfW = (groupW - Scale(30) - midGap) / 2; 

    CreateLabelAndEdit(hwnd, "服务地址:", margin + Scale(15), innerY, groupW - Scale(30), editH, ID_SERVER_EDIT, &hServerEdit, FALSE);
    innerY += lineHeight + lineGap;

    CreateLabelAndEdit(hwnd, "监听地址:", margin + Scale(15), innerY, groupW - Scale(30), editH, ID_LISTEN_EDIT, &hListenEdit, FALSE);

    curY += group1H + Scale(15);

    // ========== 高级选项 ==========
    int group2H = Scale(150);
    HWND hGroup2 = CreateWindow("BUTTON", "高级选项 (可选)", WS_VISIBLE | WS_CHILD | BS_GROUPBOX,
        margin, curY, groupW, group2H, hwnd, NULL, NULL, NULL);
    SendMessage(hGroup2, WM_SETFONT, (WPARAM)hFontUI, TRUE);
    innerY = curY + Scale(25);

    int col2X = margin + Scale(15) + halfW + midGap;

    CreateLabelAndEdit(hwnd, "身份令牌:", margin + Scale(15), innerY, groupW - Scale(30), editH, ID_TOKEN_EDIT, &hTokenEdit, FALSE);
    innerY += lineHeight + lineGap;

    CreateLabelAndEdit(hwnd, "指定IP:", margin + Scale(15), innerY, halfW, editH, ID_IP_EDIT, &hIpEdit, FALSE);
    CreateLabelAndEdit(hwnd, "DOH服务器:", col2X, innerY, halfW, editH, ID_DNS_EDIT, &hDnsEdit, FALSE);
    innerY += lineHeight + lineGap;

    CreateLabelAndEdit(hwnd, "ECH域名:", margin + Scale(15), innerY, halfW, editH, ID_ECH_EDIT, &hEchEdit, FALSE);
    CreateLabelAndEdit(hwnd, "反代IP(域名):", col2X, innerY, halfW, editH, ID_PYIP_EDIT, &hPyipEdit, FALSE);

    curY += group2H + Scale(15);

    // ========== 按钮栏 ==========
    int btnW2 = Scale(120);
    int btnH2 = Scale(38);
    int btnGap2 = Scale(20);
    int startX = margin;

    hStartBtn = CreateWindow("BUTTON", "启动代理", WS_VISIBLE | WS_CHILD | BS_DEFPUSHBUTTON,
        startX, curY, btnW2, btnH2, hwnd, (HMENU)ID_START_BTN, NULL, NULL);
    SendMessage(hStartBtn, WM_SETFONT, (WPARAM)hFontUI, TRUE);

    hStopBtn = CreateWindow("BUTTON", "停止", WS_VISIBLE | WS_CHILD | BS_PUSHBUTTON,
        startX + btnW2 + btnGap2, curY, btnW2, btnH2, hwnd, (HMENU)ID_STOP_BTN, NULL, NULL);
    SendMessage(hStopBtn, WM_SETFONT, (WPARAM)hFontUI, TRUE);
    EnableWindow(hStopBtn, FALSE);

    // 开机启动复选框
    hAutoStartCheck = CreateWindow("BUTTON", "开机启动", 
        WS_VISIBLE | WS_CHILD | WS_TABSTOP | BS_AUTOCHECKBOX,
        startX + btnW2 * 2 + btnGap2 * 2, curY + Scale(10), Scale(120), Scale(22), 
        hwnd, (HMENU)ID_AUTOSTART_CHECK, NULL, NULL);
    SendMessage(hAutoStartCheck, WM_SETFONT, (WPARAM)hFontUI, TRUE);

    HWND hClrBtn = CreateWindow("BUTTON", "清空日志", WS_VISIBLE | WS_CHILD | BS_PUSHBUTTON,
        rect.right - margin - btnW2, curY, btnW2, btnH2, hwnd, (HMENU)ID_CLEAR_LOG_BTN, NULL, NULL);
    SendMessage(hClrBtn, WM_SETFONT, (WPARAM)hFontUI, TRUE);

    curY += btnH2 + Scale(15);

    // ========== 日志区域 ==========
    HWND hLogLabel = CreateWindow("STATIC", "运行日志:", WS_VISIBLE | WS_CHILD, 
        margin, curY, Scale(100), Scale(20), hwnd, NULL, NULL, NULL);
    SendMessage(hLogLabel, WM_SETFONT, (WPARAM)hFontUI, TRUE);
    
    curY += Scale(25);

    hLogEdit = CreateWindow("EDIT", "", 
        WS_VISIBLE | WS_CHILD | WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_READONLY, 
        margin, curY, winW - (margin * 2), Scale(200), hwnd, (HMENU)ID_LOG_EDIT, NULL, NULL);
    SendMessage(hLogEdit, WM_SETFONT, (WPARAM)hFontLog, TRUE);
    SendMessage(hLogEdit, EM_SETLIMITTEXT, 0, 0);
}

// ========== 服务器管理函数 ==========

void InitDefaultServer() {
    serverCount = 1;
    currentServerIndex = 0;
    strcpy(servers[0].name, "默认服务器");
    strcpy(servers[0].server, "example.com:443");
    strcpy(servers[0].listen, "127.0.0.1:30000");
    strcpy(servers[0].token, "");
    strcpy(servers[0].ip, "");
    strcpy(servers[0].dns, "");
    strcpy(servers[0].ech, "");
    strcpy(servers[0].pyip, "");
}

void RefreshServerCombo() {
    SendMessage(hServerCombo, CB_RESETCONTENT, 0, 0);
    for (int i = 0; i < serverCount; i++) {
        SendMessage(hServerCombo, CB_ADDSTRING, 0, (LPARAM)servers[i].name);
    }
    SendMessage(hServerCombo, CB_SETCURSEL, currentServerIndex, 0);
}

void SwitchServer(int index) {
    if (index < 0 || index >= serverCount) return;
    currentServerIndex = index;
    SetControlValues();
    SaveConfig();
    char msg[512];
    sprintf(msg, "[系统] 已切换到服务器: %s\r\n", servers[index].name);
    AppendLog(msg);
}

void AddNewServer() {
    if (serverCount >= MAX_SERVERS) {
        MessageBox(hMainWindow, "服务器数量已达上限", "提示", MB_OK | MB_ICONWARNING);
        return;
    }
    
    char newName[MAX_NAME_LEN] = "新服务器";
    if (!ShowInputDialog(hMainWindow, "新增服务器", "请输入服务器名称:", newName, MAX_NAME_LEN)) {
        return;
    }
    
    for (int i = 0; i < serverCount; i++) {
        if (strcmp(servers[i].name, newName) == 0) {
            MessageBox(hMainWindow, "服务器名称已存在，请使用其他名称", "提示", MB_OK | MB_ICONWARNING);
            return;
        }
    }
    
    ServerConfig* newServer = &servers[serverCount];
    if (serverCount > 0) {
        memcpy(newServer, &servers[currentServerIndex], sizeof(ServerConfig));
    } else {
        memset(newServer, 0, sizeof(ServerConfig));
        strcpy(newServer->server, "example.com:443");
        strcpy(newServer->listen, "127.0.0.1:30000");
    }
    
    strcpy(newServer->name, newName);
    
    serverCount++;
    currentServerIndex = serverCount - 1;
    
    RefreshServerCombo();
    SetControlValues();
    SaveConfig();
    
    char logMsg[512];
    sprintf(logMsg, "[系统] 已添加新服务器: %s\r\n", newName);
    AppendLog(logMsg);
}

void DeleteCurrentServer() {
    if (serverCount <= 1) {
        MessageBox(hMainWindow, "至少需要保留一个服务器配置", "提示", MB_OK | MB_ICONWARNING);
        return;
    }
    
    char msg[512];
    sprintf(msg, "确定要删除服务器 \"%s\" 吗？", servers[currentServerIndex].name);
    if (MessageBox(hMainWindow, msg, "确认删除", MB_YESNO | MB_ICONQUESTION) != IDYES) {
        return;
    }
    
    char deletedName[MAX_NAME_LEN];
    strcpy(deletedName, servers[currentServerIndex].name);
    
    for (int i = currentServerIndex; i < serverCount - 1; i++) {
        memcpy(&servers[i], &servers[i + 1], sizeof(ServerConfig));
    }
    serverCount--;
    
    if (currentServerIndex >= serverCount) {
        currentServerIndex = serverCount - 1;
    }
    
    RefreshServerCombo();
    SetControlValues();
    SaveConfig();
    
    sprintf(msg, "[系统] 已删除服务器: %s\r\n", deletedName);
    AppendLog(msg);
}

void RenameCurrentServer() {
    char newName[MAX_NAME_LEN];
    strcpy(newName, servers[currentServerIndex].name);
    
    if (!ShowInputDialog(hMainWindow, "重命名服务器", "请输入新的服务器名称:", newName, MAX_NAME_LEN)) {
        return;
    }
    
    for (int i = 0; i < serverCount; i++) {
        if (i != currentServerIndex && strcmp(servers[i].name, newName) == 0) {
            MessageBox(hMainWindow, "服务器名称已存在，请使用其他名称", "提示", MB_OK | MB_ICONWARNING);
            return;
        }
    }
    
    char oldName[MAX_NAME_LEN];
    strcpy(oldName, servers[currentServerIndex].name);
    strcpy(servers[currentServerIndex].name, newName);
    
    RefreshServerCombo();
    SaveConfig();
    
    char logMsg[512];
    sprintf(logMsg, "[系统] 服务器已重命名: %s -> %s\r\n", oldName, newName);
    AppendLog(logMsg);
}

ServerConfig* GetCurrentServer() {
    if (currentServerIndex >= 0 && currentServerIndex < serverCount) {
        return &servers[currentServerIndex];
    }
    return &servers[0];
}

void GetControlValues() {
    ServerConfig* cfg = GetCurrentServer();
    
    char buf[MAX_URL_LEN];
    GetWindowText(hServerEdit, buf, sizeof(buf));
    strcpy(cfg->server, buf);

    GetWindowText(hListenEdit, buf, sizeof(buf));
    strcpy(cfg->listen, buf);

    GetWindowText(hTokenEdit, cfg->token, sizeof(cfg->token));
    GetWindowText(hIpEdit, cfg->ip, sizeof(cfg->ip));
    GetWindowText(hDnsEdit, cfg->dns, sizeof(cfg->dns));
    GetWindowText(hEchEdit, cfg->ech, sizeof(cfg->ech));
    GetWindowText(hPyipEdit, cfg->pyip, sizeof(cfg->pyip));
}

void SetControlValues() {
    ServerConfig* cfg = GetCurrentServer();
    
    SetWindowText(hServerEdit, cfg->server);
    SetWindowText(hListenEdit, cfg->listen);

    SetWindowText(hTokenEdit, cfg->token);
    SetWindowText(hIpEdit, cfg->ip);
    SetWindowText(hDnsEdit, cfg->dns);
    SetWindowText(hEchEdit, cfg->ech);
    SetWindowText(hPyipEdit, cfg->pyip);
}

void StartProcess() {
    ServerConfig* cfg = GetCurrentServer();
    
    char cmdLine[MAX_CMD_LEN];
    char exePath[MAX_PATH];
    
    // 构建 ech-workers.exe 的完整路径
    snprintf(exePath, MAX_PATH, "%sech-workers.exe", g_exeDir);
    
    if (GetFileAttributes(exePath) == INVALID_FILE_ATTRIBUTES) {
        char errMsg[512];
        snprintf(errMsg, sizeof(errMsg), "错误: 找不到 ech-workers.exe 文件!\n路径: %s\r\n", exePath);
        AppendLog(errMsg);
        return;
    }
    
    snprintf(cmdLine, MAX_CMD_LEN, "\"%s\"", exePath);
    #define APPEND_ARG(flag, val) if(strlen(val) > 0) { strcat(cmdLine, " " flag " \""); strcat(cmdLine, val); strcat(cmdLine, "\""); }

    APPEND_ARG("-f", cfg->server);
    APPEND_ARG("-l", cfg->listen);
    APPEND_ARG("-token", cfg->token);
    APPEND_ARG("-ip", cfg->ip);
    
    if (strlen(cfg->dns) > 0 && strcmp(cfg->dns, "dns.alidns.com/dns-query") != 0) {
        APPEND_ARG("-dns", cfg->dns);
    }
    if (strlen(cfg->ech) > 0 && strcmp(cfg->ech, "cloudflare-ech.com") != 0) {
        APPEND_ARG("-ech", cfg->ech);
    }
    APPEND_ARG("-pyip", cfg->pyip);

    SECURITY_ATTRIBUTES sa = { sizeof(SECURITY_ATTRIBUTES), NULL, TRUE };
    HANDLE hRead, hWrite;
    if (!CreatePipe(&hRead, &hWrite, &sa, 0)) return;

    STARTUPINFO si = { sizeof(si) };
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.hStdOutput = hWrite;
    si.hStdError = hWrite;
    si.wShowWindow = SW_HIDE;

    // 设置工作目录为程序所在目录
    if (CreateProcess(NULL, cmdLine, NULL, NULL, TRUE, 0, NULL, g_exeDir, &si, &processInfo)) {
        CloseHandle(hWrite);
        hLogPipe = hRead;
        hLogThread = CreateThread(NULL, 0, LogReaderThread, NULL, 0, NULL);
        isProcessRunning = TRUE;
        EnableWindow(hStartBtn, FALSE);
        EnableWindow(hStopBtn, TRUE);
        EnableWindow(hServerEdit, FALSE);
        EnableWindow(hListenEdit, FALSE);
        EnableWindow(hServerCombo, FALSE);
        
        char logMsg[512];
        sprintf(logMsg, "[系统] 已启动服务器: %s\r\n", cfg->name);
        AppendLog(logMsg);
    } else {
        CloseHandle(hRead);
        CloseHandle(hWrite);
        
        char errMsg[512];
        snprintf(errMsg, sizeof(errMsg), "[错误] 启动失败，错误代码: %d\r\n", GetLastError());
        AppendLog(errMsg);
    }
}

void StopProcess() {
    isProcessRunning = FALSE;

    if (hLogPipe) {
        CloseHandle(hLogPipe);
        hLogPipe = NULL;
    }

    if (processInfo.hProcess) {
        TerminateProcess(processInfo.hProcess, 0);
        CloseHandle(processInfo.hProcess);
        CloseHandle(processInfo.hThread);
        processInfo.hProcess = NULL;
    }

    if (hLogThread) {
        if (WaitForSingleObject(hLogThread, 500) == WAIT_TIMEOUT) {
            TerminateThread(hLogThread, 0);
        }
        CloseHandle(hLogThread);
        hLogThread = NULL;
    }
    
    if (IsWindow(hMainWindow)) {
        EnableWindow(hStartBtn, TRUE);
        EnableWindow(hStopBtn, FALSE);
        EnableWindow(hServerEdit, TRUE);
        EnableWindow(hListenEdit, TRUE);
        EnableWindow(hServerCombo, TRUE);
        AppendLog("[系统] 进程已停止。\r\n");
    }
}

void AppendLogAsync(const char* text) {
    if (!text) return;
    char* msgCopy = strdup(text); 
    if (msgCopy) {
        if (!PostMessage(hMainWindow, WM_APPEND_LOG, 0, (LPARAM)msgCopy)) {
            free(msgCopy);
        }
    }
}

DWORD WINAPI LogReaderThread(LPVOID lpParam) {
    (void)lpParam;
    char buf[1024];
    char u8Buf[2048];
    DWORD read;
    
    while (isProcessRunning && hLogPipe) {
        if (ReadFile(hLogPipe, buf, sizeof(buf)-1, &read, NULL) && read > 0) {
            buf[read] = 0;
            int wLen = MultiByteToWideChar(CP_UTF8, 0, buf, -1, NULL, 0);
            if (wLen > 0) {
                WCHAR* wBuf = (WCHAR*)malloc(wLen * sizeof(WCHAR));
                if (wBuf) {
                    MultiByteToWideChar(CP_UTF8, 0, buf, -1, wBuf, wLen);
                    WideCharToMultiByte(CP_ACP, 0, wBuf, -1, u8Buf, sizeof(u8Buf), NULL, NULL);
                    AppendLogAsync(u8Buf);
                    free(wBuf);
                }
            } else {
                AppendLogAsync(buf);
            }
        } else {
            break; 
        }
    }
    return 0;
}

void AppendLog(const char* text) {
    if (!IsWindow(hLogEdit)) return;
    
    int currentLen = GetWindowTextLength(hLogEdit);
    
    // 限制日志最大长度为80KB
    if (currentLen > 80000) {
        SendMessage(hLogEdit, WM_SETREDRAW, FALSE, 0);
        SendMessage(hLogEdit, EM_SETSEL, 0, 32000);  // 删除前32KB
        SendMessage(hLogEdit, EM_REPLACESEL, FALSE, (LPARAM)"");
        SendMessage(hLogEdit, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(hLogEdit, NULL, TRUE);
    }
    
    int len = GetWindowTextLength(hLogEdit);
    SendMessage(hLogEdit, EM_SETSEL, len, len);
    SendMessage(hLogEdit, EM_REPLACESEL, FALSE, (LPARAM)text);
}

void SaveConfig() {
    char configPath[MAX_PATH];
    GetConfigFilePath(configPath, MAX_PATH);
    
    FILE* f = fopen(configPath, "w");
    if (!f) return;
    
    fprintf(f, "[Settings]\n");
    fprintf(f, "current_server=%d\n", currentServerIndex);
    fprintf(f, "server_count=%d\n\n", serverCount);
    
    for (int i = 0; i < serverCount; i++) {
        fprintf(f, "[Server%d]\n", i);
        fprintf(f, "name=%s\n", servers[i].name);
        fprintf(f, "server=%s\n", servers[i].server);
        fprintf(f, "listen=%s\n", servers[i].listen);
        fprintf(f, "token=%s\n", servers[i].token);
        fprintf(f, "ip=%s\n", servers[i].ip);
        fprintf(f, "dns=%s\n", servers[i].dns);
        fprintf(f, "ech=%s\n", servers[i].ech);
        fprintf(f, "pyip=%s\n\n", servers[i].pyip);
    }
    
    fclose(f);
}

void LoadConfig() {
    char configPath[MAX_PATH];
    GetConfigFilePath(configPath, MAX_PATH);
    
    FILE* f = fopen(configPath, "r");
    if (!f) return;
    
    char line[MAX_URL_LEN];
    int currentSection = -1;
    
    while (fgets(line, sizeof(line), f)) {
        char* newline = strchr(line, '\n');
        if (newline) *newline = 0;
        
        if (line[0] == 0 || line[0] == ';' || line[0] == '#') continue;
        
        if (line[0] == '[') {
            if (strncmp(line, "[Settings]", 10) == 0) {
                currentSection = -1;
            } else if (strncmp(line, "[Server", 7) == 0) {
                int idx;
                if (sscanf(line, "[Server%d]", &idx) == 1) {
                    currentSection = idx;
                }
            }
            continue;
        }
        
        char* val = strchr(line, '=');
        if (!val) continue;
        *val++ = 0;
        
        if (currentSection == -1) {
            if (strcmp(line, "current_server") == 0) {
                currentServerIndex = atoi(val);
            } else if (strcmp(line, "server_count") == 0) {
                serverCount = atoi(val);
                if (serverCount > MAX_SERVERS) serverCount = MAX_SERVERS;
                if (serverCount < 0) serverCount = 0;
            }
        } else if (currentSection >= 0 && currentSection < MAX_SERVERS) {
            ServerConfig* srv = &servers[currentSection];
            if (strcmp(line, "name") == 0) {
                strncpy(srv->name, val, MAX_NAME_LEN - 1);
                srv->name[MAX_NAME_LEN - 1] = 0;
            } else if (strcmp(line, "server") == 0) {
                strncpy(srv->server, val, MAX_URL_LEN - 1);
            } else if (strcmp(line, "listen") == 0) {
                strncpy(srv->listen, val, MAX_SMALL_LEN - 1);
            } else if (strcmp(line, "token") == 0) {
                strncpy(srv->token, val, MAX_URL_LEN - 1);
            } else if (strcmp(line, "ip") == 0) {
                strncpy(srv->ip, val, MAX_SMALL_LEN - 1);
            } else if (strcmp(line, "dns") == 0) {
                strncpy(srv->dns, val, MAX_SMALL_LEN - 1);
            } else if (strcmp(line, "ech") == 0) {
                strncpy(srv->ech, val, MAX_SMALL_LEN - 1);
            } else if (strcmp(line, "pyip") == 0) {
                strncpy(srv->pyip, val, MAX_SMALL_LEN - 1);
            }
        }
    }
    
    fclose(f);
    
    if (currentServerIndex < 0 || currentServerIndex >= serverCount) {
        currentServerIndex = 0;
    }
}
// ==================== 节点测速 ====================
// 说明：测试通过「以 -test 参数启动 ech-workers.exe 子进程」实现，
//       与真实使用同一条链路（WSS + TLS1.3 + ECH → Worker → CONNECT → 目标站点），
//       不占用代理端口，也不影响正在运行的代理进程。
//       输出行协议（制表符分隔）：
//         ECH<TAB><ech_ms>
//         SITE<TAB><url><TAB><ok><TAB><total_ms><TAB><ws_ms><TAB><ms><TAB><status><TAB><err>

#define TEST_SITE_LABEL_W 22

// 把 Go 进程输出的 UTF-8 转成当前 ANSI 代码页（GBK），与日志处理保持一致
static void Utf8ToAnsi(const char* src, char* dst, int dstSize) {
    if (dstSize <= 0) return;
    dst[0] = 0;
    if (!src) return;

    int wLen = MultiByteToWideChar(CP_UTF8, 0, src, -1, NULL, 0);
    if (wLen > 0) {
        WCHAR* wBuf = (WCHAR*)malloc(wLen * sizeof(WCHAR));
        if (wBuf) {
            MultiByteToWideChar(CP_UTF8, 0, src, -1, wBuf, wLen);
            WideCharToMultiByte(CP_ACP, 0, wBuf, -1, dst, dstSize, NULL, NULL);
            free(wBuf);
            return;
        }
    }
    // 转换失败时原样拷贝（截断）
    strncpy(dst, src, dstSize - 1);
    dst[dstSize - 1] = 0;
}

// 站点显示名（去掉协议与末尾斜杠，便于对齐）
static void TestSiteLabel(const char* url, char* out, int outSize) {
    const char* p = url;
    if (strncmp(p, "https://", 8) == 0) p += 8;
    else if (strncmp(p, "http://", 7) == 0) p += 7;
    strncpy(out, p, outSize - 1);
    out[outSize - 1] = 0;
    size_t len = strlen(out);
    while (len > 0 && (out[len - 1] == '/' || out[len - 1] == ' ')) {
        out[--len] = 0;
    }
}

// 解析一行 SITE 记录并格式化为展示文本。
// 行格式：SITE<TAB>url<TAB>ok<TAB>total_ms<TAB>ws_ms<TAB>ms<TAB>status<TAB>err
// 返回 0 表示解析成功。
static int FormatSiteLine(char* line, char* out, int outSize) {
    if (!line || !out || outSize <= 0) return -1;
    out[0] = 0;

    // 拆成最多 8 个字段；err 是最后一段，可能含空格
    char* fields[8] = {0};
    int nf = 0;
    char* cur = line;
    while (nf < 7) {
        fields[nf++] = cur;
        char* tab = strchr(cur, '\t');
        if (!tab) break;
        *tab = 0;
        cur = tab + 1;
    }
    if (nf == 7) fields[7] = cur;
    if (nf < 7) return -1;

    const char* url = fields[1];
    int ok = atoi(fields[2]);
    long totalMs = atol(fields[3]);
    long wsMs = atol(fields[4]);
    long ms = atol(fields[5]);
    int status = atoi(fields[6]);
    const char* err = fields[7] ? fields[7] : "";

    char label[128];
    TestSiteLabel(url, label, sizeof(label));

    if (ok) {
        snprintf(out, outSize, "  %-*s  合计 %ld ms（建连 %ld / 访问 %ld）",
                 TEST_SITE_LABEL_W, label, totalMs, wsMs, ms);
        if (status != 200) {
            size_t len = strlen(out);
            snprintf(out + len, outSize - len, "（HTTP %d）", status);
        }
    } else {
        snprintf(out, outSize, "  %-*s  失败: %s",
                 TEST_SITE_LABEL_W, label, err[0] ? err : "未知错误");
    }
    size_t len = strlen(out);
    snprintf(out + len, outSize - len, "\r\n");
    return 0;
}

// 启动 ech-workers.exe -test 并解析其输出；返回 0 表示成功拿到结果
static int RunTestForServer(const ServerConfig* cfg, char* report, int reportSize) {
    char exePath[MAX_PATH];
    snprintf(exePath, sizeof(exePath), "%sech-workers.exe", g_exeDir);
    if (GetFileAttributes(exePath) == INVALID_FILE_ATTRIBUTES) {
        snprintf(report, reportSize, "  未找到 ech-workers.exe，无法测试\r\n");
        return -1;
    }

    char cmdLine[MAX_CMD_LEN];
    snprintf(cmdLine, sizeof(cmdLine), "\"%s\" -test", exePath);
    #define TEST_APPEND_ARG(flag, val) if (strlen(val) > 0) { strcat(cmdLine, " " flag " \""); strcat(cmdLine, val); strcat(cmdLine, "\""); }
    TEST_APPEND_ARG("-f", cfg->server);
    TEST_APPEND_ARG("-token", cfg->token);
    TEST_APPEND_ARG("-ip", cfg->ip);
    TEST_APPEND_ARG("-dns", cfg->dns);
    TEST_APPEND_ARG("-ech", cfg->ech);
    TEST_APPEND_ARG("-pyip", cfg->pyip);
    #undef TEST_APPEND_ARG

    SECURITY_ATTRIBUTES sa = { sizeof(SECURITY_ATTRIBUTES), NULL, TRUE };
    HANDLE hRead = NULL, hWrite = NULL;
    if (!CreatePipe(&hRead, &hWrite, &sa, 0)) {
        snprintf(report, reportSize, "  无法创建管道\r\n");
        return -1;
    }
    SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFO si = {0};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.hStdOutput = hWrite;
    si.hStdError = hWrite;
    si.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION pi = {0};
    BOOL started = CreateProcess(NULL, cmdLine, NULL, NULL, TRUE, CREATE_NO_WINDOW,
                                 NULL, g_exeDir, &si, &pi);
    CloseHandle(hWrite);

    if (!started) {
        CloseHandle(hRead);
        snprintf(report, reportSize, "  启动失败，错误代码: %lu\r\n", (unsigned long)GetLastError());
        return -1;
    }

    // 读取全部输出（-test 模式输出量很小，且有内部超时，正常会在 30 秒内结束）
    static char raw[65536];
    int rawLen = 0;
    DWORD got = 0;
    while (rawLen < (int)sizeof(raw) - 1 &&
           ReadFile(hRead, raw + rawLen, (DWORD)(sizeof(raw) - 1 - rawLen), &got, NULL) && got > 0) {
        rawLen += (int)got;
    }
    raw[rawLen] = 0;

    WaitForSingleObject(pi.hProcess, 120000);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    CloseHandle(hRead);

    char* ansi = (char*)malloc((size_t)rawLen * 3 + 16);
    if (!ansi) {
        if (reportSize > 0) report[0] = 0;
        return -1;
    }
    Utf8ToAnsi(raw, ansi, rawLen * 3 + 16);

    int used = 0;
    int siteCount = 0;
    char* line = strtok(ansi, "\r\n");
    while (line && used < reportSize - 1) {
        if (strncmp(line, "SITE\t", 5) == 0) {
            char formatted[1024];
            if (FormatSiteLine(line, formatted, sizeof(formatted)) == 0) {
                used += snprintf(report + used, reportSize - used, "%s", formatted);
                siteCount++;
            }
        }
        line = strtok(NULL, "\r\n");
    }

    free(ansi);

    if (siteCount == 0) {
        snprintf(report, reportSize, "  没有返回测试结果（ech-workers.exe 可能不支持 -test，请使用新版）\r\n");
        return -1;
    }
    return 0;
}

typedef struct {
    int count;
    ServerConfig* items;
} TestJob;

DWORD WINAPI TestAllServersThread(LPVOID lpParam) {
    TestJob* job = (TestJob*)lpParam;
    int reportSize = 8192 + job->count * 2048;
    char* report = (char*)malloc(reportSize);
    if (!report) {
        if (job->items) free(job->items);
        free(job);
        return 0;
    }
    report[0] = 0;
    int used = 0;

    DWORD startTick = GetTickCount();
    for (int i = 0; i < job->count; i++) {
        if (used >= reportSize - 4096) break;

        char one[8192];
        one[0] = 0;
        RunTestForServer(&job->items[i], one, sizeof(one));

        used += snprintf(report + used, reportSize - used, "【%s】\r\n%s\r\n",
                         job->items[i].name, one);

        char progress[512];
        snprintf(progress, sizeof(progress), "[测试] 已完成 %d/%d: %s\r\n", i + 1, job->count, job->items[i].name);
        AppendLogAsync(progress);
    }

    DWORD elapsed = (GetTickCount() - startTick) / 1000;
    char header[256];
    snprintf(header, sizeof(header), "共 %d 个服务器，用时 %lu 秒\r\n\r\n", job->count, (unsigned long)elapsed);

    int totalSize = (int)strlen(header) + used + 512;
    char* finalReport = (char*)malloc(totalSize);
    if (finalReport) {
        snprintf(finalReport, totalSize, "%s%s", header, report);
        if (!PostMessage(hMainWindow, WM_SHOW_TEST_RESULT, 0, (LPARAM)finalReport)) {
            free(finalReport);
        }
    }

    free(report);
    if (job->items) free(job->items);
    free(job);
    return 0;
}

void TestAllServers() {
    if (g_testing) return;

    // 保存当前编辑内容，保证测试的是界面上看到的最新配置
    GetControlValues();
    SaveConfig();

    if (serverCount <= 0) {
        MessageBox(hMainWindow, "没有可测试的服务器", "提示", MB_OK | MB_ICONWARNING);
        return;
    }

    TestJob* job = (TestJob*)malloc(sizeof(TestJob));
    if (!job) return;
    job->count = serverCount;
    job->items = (ServerConfig*)malloc(sizeof(ServerConfig) * serverCount);
    if (!job->items) {
        free(job);
        return;
    }
    memcpy(job->items, servers, sizeof(ServerConfig) * serverCount);

    g_testing = TRUE;
    if (hTestBtn) EnableWindow(hTestBtn, FALSE);
    if (hBatchTestBtn) EnableWindow(hBatchTestBtn, FALSE);

    char logMsg[256];
    snprintf(logMsg, sizeof(logMsg), "[测试] 开始测试 %d 个服务器（每个服务器测试 2 个站点）...\r\n", serverCount);
    AppendLog(logMsg);

    HANDLE hThread = CreateThread(NULL, 0, TestAllServersThread, job, 0, NULL);
    if (hThread) {
        CloseHandle(hThread);
    } else {
        g_testing = FALSE;
        if (hTestBtn) EnableWindow(hTestBtn, TRUE);
        if (hBatchTestBtn) EnableWindow(hBatchTestBtn, TRUE);
        free(job->items);
        free(job);
        AppendLog("[测试] 无法创建测试线程\r\n");
    }
}

LRESULT CALLBACK TestResultDialogProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
        case WM_CREATE: {
            char* text = (char*)((CREATESTRUCT*)lParam)->lpCreateParams;

            int dlgW = Scale(760);
            int dlgH = Scale(560);
            int margin = Scale(15);
            int btnW = Scale(100);
            int btnH = Scale(30);

            HWND hEdit = CreateWindow("EDIT", text,
                WS_VISIBLE | WS_CHILD | WS_BORDER | WS_VSCROLL | WS_HSCROLL |
                ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
                margin, margin,
                dlgW - margin * 2 - Scale(16), dlgH - margin * 3 - btnH,
                hwnd, (HMENU)ID_TEST_RESULT_EDIT, NULL, NULL);
            SendMessage(hEdit, WM_SETFONT, (WPARAM)hFontLog, TRUE);

            HWND hOk = CreateWindow("BUTTON", "确定",
                WS_VISIBLE | WS_CHILD | WS_TABSTOP | BS_DEFPUSHBUTTON,
                (dlgW - btnW) / 2, dlgH - margin - btnH - Scale(8), btnW, btnH,
                hwnd, (HMENU)ID_TEST_RESULT_OK, NULL, NULL);
            SendMessage(hOk, WM_SETFONT, (WPARAM)hFontUI, TRUE);

            SetFocus(hOk);
            return 0;
        }

        case WM_COMMAND:
            if (LOWORD(wParam) == ID_TEST_RESULT_OK) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;

        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
    }
    return DefWindowProc(hwnd, uMsg, wParam, lParam);
}

void ShowTestResultDialog(const char* text) {
    int dlgW = Scale(760);
    int dlgH = Scale(560);

    RECT parentRect;
    GetWindowRect(hMainWindow, &parentRect);
    int x = parentRect.left + (parentRect.right - parentRect.left - dlgW) / 2;
    int y = parentRect.top + (parentRect.bottom - parentRect.top - dlgH) / 2;

    HWND hDlg = CreateWindowEx(
        WS_EX_DLGMODALFRAME | WS_EX_TOPMOST,
        "TestResultDialog",
        "测速结果",
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        x, y, dlgW, dlgH,
        hMainWindow,
        NULL,
        GetModuleHandle(NULL),
        (LPVOID)text
    );
    if (!hDlg) return;

    ShowWindow(hDlg, SW_SHOW);
    UpdateWindow(hDlg);

    EnableWindow(hMainWindow, FALSE);

    MSG msg;
    while (IsWindow(hDlg) && GetMessage(&msg, NULL, 0, 0)) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            PostMessage(hDlg, WM_COMMAND, ID_TEST_RESULT_OK, 0);
            continue;
        }
        if (!IsDialogMessage(hDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
    }

    EnableWindow(hMainWindow, TRUE);
    SetForegroundWindow(hMainWindow);
    SetActiveWindow(hMainWindow);
}

// ==================== 批量 IP 测速 ====================

#define BATCH_TEST_URL        "https://www.youtube.com/"
#define BATCH_TEST_TIMEOUT_MS 20000

typedef struct {
    char* buffer;
    int bufferSize;
    BOOL result;
} BatchIpDialogData;

typedef struct {
    int index;
    char ip[MAX_SMALL_LEN];
    BOOL ok;
    long totalMs;
    int status;
    char gl[32];
    char err[512];
} BatchIpResult;

typedef struct {
    ServerConfig baseCfg;
    int count;
    char** ips;
} BatchTestJob;

static BOOL HasAnyBatchIpLine(const char* text) {
    if (!text) return FALSE;
    const char* p = text;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (!*p) break;
        if (*p == '#') {
            while (*p && *p != '\n') p++;
            continue;
        }
        return TRUE;
    }
    return FALSE;
}

LRESULT CALLBACK BatchIpDialogProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    BatchIpDialogData* pData;

    switch (uMsg) {
        case WM_CREATE: {
            pData = (BatchIpDialogData*)((CREATESTRUCT*)lParam)->lpCreateParams;
            SetWindowLongPtr(hwnd, GWLP_USERDATA, (LONG_PTR)pData);

            int dlgW = Scale(480);
            int dlgH = Scale(360);
            int margin = Scale(15);
            int btnW = Scale(88);
            int btnH = Scale(30);
            int labelH = Scale(22);

            HWND hPrompt = CreateWindow("STATIC",
                "请输入要测试的服务端 IP（每行一个，支持 IPv4 / IPv6 / IP:端口）：",
                WS_VISIBLE | WS_CHILD,
                margin, margin, dlgW - margin * 2 - Scale(10), labelH,
                hwnd, NULL, NULL, NULL);
            SendMessage(hPrompt, WM_SETFONT, (WPARAM)hFontUI, TRUE);

            HWND hEdit = CreateWindow("EDIT", "",
                WS_VISIBLE | WS_CHILD | WS_TABSTOP | WS_BORDER | WS_VSCROLL |
                ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN,
                margin, margin + labelH + Scale(6),
                dlgW - margin * 2 - Scale(14), dlgH - margin * 3 - labelH - btnH - Scale(24),
                hwnd, (HMENU)ID_BATCH_EDIT, NULL, NULL);
            SendMessage(hEdit, WM_SETFONT, (WPARAM)hFontLog, TRUE);
            SendMessage(hEdit, EM_SETLIMITTEXT, (WPARAM)(pData->bufferSize - 1), 0);

            HWND hOK = CreateWindow("BUTTON", "确认",
                WS_VISIBLE | WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON,
                dlgW - margin * 2 - btnW * 2 - Scale(14), dlgH - margin - btnH - Scale(14),
                btnW, btnH,
                hwnd, (HMENU)ID_BATCH_OK, NULL, NULL);
            SendMessage(hOK, WM_SETFONT, (WPARAM)hFontUI, TRUE);

            HWND hCancel = CreateWindow("BUTTON", "取消",
                WS_VISIBLE | WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON,
                dlgW - margin - btnW - Scale(14), dlgH - margin - btnH - Scale(14),
                btnW, btnH,
                hwnd, (HMENU)ID_BATCH_CANCEL, NULL, NULL);
            SendMessage(hCancel, WM_SETFONT, (WPARAM)hFontUI, TRUE);

            SetFocus(hEdit);
            return 0;
        }

        case WM_COMMAND:
            pData = (BatchIpDialogData*)GetWindowLongPtr(hwnd, GWLP_USERDATA);
            if (!pData) break;

            switch (LOWORD(wParam)) {
                case ID_BATCH_OK: {
                    HWND hEdit = GetDlgItem(hwnd, ID_BATCH_EDIT);
                    GetWindowText(hEdit, pData->buffer, pData->bufferSize);
                    if (!HasAnyBatchIpLine(pData->buffer)) {
                        MessageBox(hwnd, "请至少输入一个有效的 IP！", "提示", MB_OK | MB_ICONWARNING);
                        SetFocus(hEdit);
                        return 0;
                    }
                    pData->result = TRUE;
                    DestroyWindow(hwnd);
                    return 0;
                }

                case ID_BATCH_CANCEL:
                    pData->result = FALSE;
                    DestroyWindow(hwnd);
                    return 0;
            }
            break;

        case WM_CLOSE:
            pData = (BatchIpDialogData*)GetWindowLongPtr(hwnd, GWLP_USERDATA);
            if (pData) pData->result = FALSE;
            DestroyWindow(hwnd);
            return 0;
    }

    return DefWindowProc(hwnd, uMsg, wParam, lParam);
}

BOOL ShowBatchIpDialog(HWND parent, char* buffer, int bufferSize) {
    BatchIpDialogData data;
    data.buffer = buffer;
    data.bufferSize = bufferSize;
    data.result = FALSE;

    int dlgW = Scale(480);
    int dlgH = Scale(360);

    RECT parentRect;
    GetWindowRect(parent, &parentRect);
    int x = parentRect.left + (parentRect.right - parentRect.left - dlgW) / 2;
    int y = parentRect.top + (parentRect.bottom - parentRect.top - dlgH) / 2;

    HWND hDlg = CreateWindowEx(
        WS_EX_DLGMODALFRAME | WS_EX_TOPMOST,
        "BatchIpDialog",
        "批量测试 IP",
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        x, y, dlgW, dlgH,
        parent,
        NULL,
        GetModuleHandle(NULL),
        &data
    );
    if (!hDlg) return FALSE;

    ShowWindow(hDlg, SW_SHOW);
    UpdateWindow(hDlg);
    EnableWindow(parent, FALSE);

    MSG msg;
    while (IsWindow(hDlg) && GetMessage(&msg, NULL, 0, 0)) {
        // 多行输入框需要保留 Enter 换行，只拦截 Esc 取消
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            PostMessage(hDlg, WM_COMMAND, ID_BATCH_CANCEL, 0);
            continue;
        }
        if (!IsDialogMessage(hDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
    }

    EnableWindow(parent, TRUE);
    SetForegroundWindow(parent);
    SetActiveWindow(parent);

    return data.result;
}

static int CompareBatchIpResult(const void* a, const void* b) {
    const BatchIpResult* ra = (const BatchIpResult*)a;
    const BatchIpResult* rb = (const BatchIpResult*)b;
    if (ra->ok != rb->ok) return ra->ok ? -1 : 1;
    if (ra->ok && ra->totalMs != rb->totalMs) {
        return (ra->totalMs < rb->totalMs) ? -1 : 1;
    }
    return (ra->index < rb->index) ? -1 : (ra->index > rb->index ? 1 : 0);
}

static void RunBatchTestForIP(const ServerConfig* baseCfg, const char* ip, BatchIpResult* out) {
    out->ok = FALSE;
    out->totalMs = -1;
    out->status = 0;
    out->gl[0] = 0;
    out->err[0] = 0;
    strncpy(out->ip, ip, sizeof(out->ip) - 1);
    out->ip[sizeof(out->ip) - 1] = 0;

    char exePath[MAX_PATH];
    snprintf(exePath, sizeof(exePath), "%sech-workers.exe", g_exeDir);
    if (GetFileAttributes(exePath) == INVALID_FILE_ATTRIBUTES) {
        snprintf(out->err, sizeof(out->err), "未找到 ech-workers.exe");
        return;
    }

    char cmdLine[MAX_CMD_LEN];
    snprintf(cmdLine, sizeof(cmdLine),
        "\"%s\" -test -test-gl -test-urls \"%s\" -test-timeout %d",
        exePath, BATCH_TEST_URL, BATCH_TEST_TIMEOUT_MS);
    #define BATCH_APPEND_ARG(flag, val) if (strlen(val) > 0) { strcat(cmdLine, " " flag " \""); strcat(cmdLine, val); strcat(cmdLine, "\""); }
    BATCH_APPEND_ARG("-f", baseCfg->server);
    BATCH_APPEND_ARG("-token", baseCfg->token);
    BATCH_APPEND_ARG("-dns", baseCfg->dns);
    BATCH_APPEND_ARG("-ech", baseCfg->ech);
    BATCH_APPEND_ARG("-pyip", baseCfg->pyip);
    BATCH_APPEND_ARG("-ip", ip);
    #undef BATCH_APPEND_ARG

    SECURITY_ATTRIBUTES sa = { sizeof(SECURITY_ATTRIBUTES), NULL, TRUE };
    HANDLE hRead = NULL, hWrite = NULL;
    if (!CreatePipe(&hRead, &hWrite, &sa, 0)) {
        snprintf(out->err, sizeof(out->err), "无法创建管道");
        return;
    }
    SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFO si = {0};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.hStdOutput = hWrite;
    si.hStdError = hWrite;
    si.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION pi = {0};
    BOOL started = CreateProcess(NULL, cmdLine, NULL, NULL, TRUE, CREATE_NO_WINDOW,
                                 NULL, g_exeDir, &si, &pi);
    CloseHandle(hWrite);

    if (!started) {
        CloseHandle(hRead);
        snprintf(out->err, sizeof(out->err), "启动失败，错误代码: %lu", (unsigned long)GetLastError());
        return;
    }

    char* raw = (char*)malloc(65536);
    if (!raw) {
        WaitForSingleObject(pi.hProcess, 60000);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        CloseHandle(hRead);
        snprintf(out->err, sizeof(out->err), "内存不足");
        return;
    }
    int rawLen = 0;
    DWORD got = 0;
    while (rawLen < 65535 &&
           ReadFile(hRead, raw + rawLen, (DWORD)(65535 - rawLen), &got, NULL) && got > 0) {
        rawLen += (int)got;
    }
    raw[rawLen] = 0;

    WaitForSingleObject(pi.hProcess, 60000);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    CloseHandle(hRead);

    char* ansi = (char*)malloc((size_t)rawLen * 3 + 16);
    if (!ansi) {
        free(raw);
        snprintf(out->err, sizeof(out->err), "内存不足");
        return;
    }
    Utf8ToAnsi(raw, ansi, rawLen * 3 + 16);
    free(raw);

    BOOL gotSite = FALSE;
    char* line = strtok(ansi, "\r\n");
    while (line) {
        if (strncmp(line, "SITE\t", 5) == 0 && !gotSite) {
            char* fields[8] = {0};
            int nf = 0;
            char* cur = line;
            while (nf < 7) {
                fields[nf++] = cur;
                char* tab = strchr(cur, '\t');
                if (!tab) break;
                *tab = 0;
                cur = tab + 1;
            }
            if (nf == 7) fields[7] = cur;
            if (nf >= 7) {
                gotSite = TRUE;
                out->ok = (atoi(fields[2]) == 1);
                out->totalMs = atol(fields[3]);
                out->status = atoi(fields[6]);
                if (fields[7]) {
                    strncpy(out->err, fields[7], sizeof(out->err) - 1);
                    out->err[sizeof(out->err) - 1] = 0;
                }
            }
        } else if (strncmp(line, "GL\t", 3) == 0) {
            char* tab1 = strchr(line + 3, '\t');
            if (tab1) {
                const char* glVal = tab1 + 1;
                strncpy(out->gl, glVal, sizeof(out->gl) - 1);
                out->gl[sizeof(out->gl) - 1] = 0;
            }
        }
        line = strtok(NULL, "\r\n");
    }

    free(ansi);

    if (!gotSite) {
        snprintf(out->err, sizeof(out->err), "没有返回测试结果（请使用新版 ech-workers.exe）");
    }
}

DWORD WINAPI BatchTestThread(LPVOID lpParam) {
    BatchTestJob* job = (BatchTestJob*)lpParam;
    BatchIpResult* results = (BatchIpResult*)calloc((size_t)job->count, sizeof(BatchIpResult));
    if (!results) {
        for (int i = 0; i < job->count; i++) free(job->ips[i]);
        free(job->ips);
        free(job);
        PostMessage(hMainWindow, WM_SHOW_TEST_RESULT, 0, (LPARAM)NULL);
        return 0;
    }

    DWORD startTick = GetTickCount();
    int okCount = 0;
    for (int i = 0; i < job->count; i++) {
        results[i].index = i;
        RunBatchTestForIP(&job->baseCfg, job->ips[i], &results[i]);
        if (results[i].ok) okCount++;

        char progress[1024];
        if (results[i].ok) {
            snprintf(progress, sizeof(progress),
                     "[批量测试] %d/%d %s -> %ld ms  地区: %s\r\n",
                     i + 1, job->count, results[i].ip, results[i].totalMs,
                     results[i].gl[0] ? results[i].gl : "未知");
        } else {
            snprintf(progress, sizeof(progress),
                     "[批量测试] %d/%d %s -> 失败: %s\r\n",
                     i + 1, job->count, results[i].ip,
                     results[i].err[0] ? results[i].err : "未知错误");
        }
        AppendLogAsync(progress);
    }

    DWORD elapsed = (GetTickCount() - startTick) / 1000;
    qsort(results, (size_t)job->count, sizeof(BatchIpResult), CompareBatchIpResult);

    int reportSize = 2048 + job->count * 768;
    char* finalReport = (char*)malloc((size_t)reportSize);
    if (finalReport) {
        int used = snprintf(finalReport, (size_t)reportSize,
            "目标：%s\r\n共 %d 个 IP，成功 %d 个，失败 %d 个，用时 %lu 秒（按耗时从快到慢排序）\r\n\r\n"
            "%-30s  %-16s  %s\r\n"
            "----------------------------------------------------------------\r\n",
            BATCH_TEST_URL, job->count, okCount, job->count - okCount,
            (unsigned long)elapsed, "IP", "加载耗时", "地区");

        for (int i = 0; i < job->count && used < reportSize - 512; i++) {
            if (results[i].ok) {
                char msBuf[64];
                if (results[i].status != 0 && results[i].status != 200) {
                    snprintf(msBuf, sizeof(msBuf), "%ld ms (HTTP %d)", results[i].totalMs, results[i].status);
                } else {
                    snprintf(msBuf, sizeof(msBuf), "%ld ms", results[i].totalMs);
                }
                used += snprintf(finalReport + used, (size_t)(reportSize - used),
                    "%-30s  %-16s  %s\r\n",
                    results[i].ip, msBuf, results[i].gl[0] ? results[i].gl : "未知");
            } else {
                used += snprintf(finalReport + used, (size_t)(reportSize - used),
                    "%-30s  失败: %s\r\n",
                    results[i].ip, results[i].err[0] ? results[i].err : "未知错误");
            }
        }

        if (!PostMessage(hMainWindow, WM_SHOW_TEST_RESULT, 0, (LPARAM)finalReport)) {
            free(finalReport);
        }
    } else {
        PostMessage(hMainWindow, WM_SHOW_TEST_RESULT, 0, (LPARAM)NULL);
    }

    free(results);
    for (int i = 0; i < job->count; i++) free(job->ips[i]);
    free(job->ips);
    free(job);
    return 0;
}

void BatchTestIPs() {
    if (g_testing) return;

    // 读取界面最新参数，但不覆盖当前配置的指定服务端 IP
    GetControlValues();
    ServerConfig* cur = GetCurrentServer();
    if (!cur) return;

    ServerConfig baseCfg = *cur;
    if (strlen(baseCfg.server) == 0) {
        MessageBox(hMainWindow, "请先填写服务地址", "提示", MB_OK | MB_ICONWARNING);
        SetFocus(hServerEdit);
        return;
    }

    char exePath[MAX_PATH];
    snprintf(exePath, sizeof(exePath), "%sech-workers.exe", g_exeDir);
    if (GetFileAttributes(exePath) == INVALID_FILE_ATTRIBUTES) {
        MessageBox(hMainWindow, "未找到 ech-workers.exe，无法测试", "提示", MB_OK | MB_ICONWARNING);
        return;
    }

    char* inputBuf = (char*)calloc(65536, 1);
    if (!inputBuf) return;

    if (!ShowBatchIpDialog(hMainWindow, inputBuf, 65536)) {
        free(inputBuf);
        return;
    }

    int cap = 32;
    int count = 0;
    char** ips = (char**)malloc(sizeof(char*) * (size_t)cap);
    if (!ips) {
        free(inputBuf);
        return;
    }

    char* line = strtok(inputBuf, "\r\n");
    while (line) {
        while (*line == ' ' || *line == '\t') line++;
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == ' ' || line[len - 1] == '\t')) {
            line[--len] = 0;
        }
        if (len > 0 && line[0] != '#' && strchr(line, '"') == NULL) {
            BOOL dup = FALSE;
            for (int k = 0; k < count; k++) {
                if (strcmp(ips[k], line) == 0) {
                    dup = TRUE;
                    break;
                }
            }
            if (!dup) {
                if (count >= cap) {
                    cap *= 2;
                    char** next = (char**)realloc(ips, sizeof(char*) * (size_t)cap);
                    if (!next) break;
                    ips = next;
                }
                char* copy = (char*)malloc(len + 1);
                if (!copy) break;
                memcpy(copy, line, len + 1);
                ips[count++] = copy;
            }
        }
        line = strtok(NULL, "\r\n");
    }
    free(inputBuf);

    if (count == 0) {
        free(ips);
        MessageBox(hMainWindow, "没有有效的 IP 可测试", "提示", MB_OK | MB_ICONWARNING);
        return;
    }

    BatchTestJob* job = (BatchTestJob*)malloc(sizeof(BatchTestJob));
    if (!job) {
        for (int i = 0; i < count; i++) free(ips[i]);
        free(ips);
        return;
    }
    job->baseCfg = baseCfg;
    job->count = count;
    job->ips = ips;

    g_testing = TRUE;
    if (hTestBtn) EnableWindow(hTestBtn, FALSE);
    if (hBatchTestBtn) EnableWindow(hBatchTestBtn, FALSE);

    char logMsg[256];
    snprintf(logMsg, sizeof(logMsg), "[批量测试] 开始测试 %d 个 IP（目标: %s）...\r\n", count, BATCH_TEST_URL);
    AppendLog(logMsg);

    HANDLE hThread = CreateThread(NULL, 0, BatchTestThread, job, 0, NULL);
    if (hThread) {
        CloseHandle(hThread);
    } else {
        g_testing = FALSE;
        if (hTestBtn) EnableWindow(hTestBtn, TRUE);
        if (hBatchTestBtn) EnableWindow(hBatchTestBtn, TRUE);
        for (int i = 0; i < count; i++) free(ips[i]);
        free(ips);
        free(job);
        AppendLog("[批量测试] 无法创建测试线程\r\n");
    }
}
