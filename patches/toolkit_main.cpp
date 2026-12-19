#pragma GCC optimize(3) //优化
#include <windows.h>
#include <tlhelp32.h>
#include <winternl.h>
#include <fltuser.h>
#include <userenv.h>
#include <commctrl.h>
#include <versionhelpers.h>
#include <string>
#include <vector>
#include <cstdlib>
#include <ctime>
#include <cmath>
#include <shlwapi.h>  // 用于PathRemoveFileSpec和PathAppend
#include <psapi.h>
#include <cstdarg>
#include <cstdio>
#undef UNICODE
#undef _UNICODE

BOOL GetMythwarePasswordFromRegedit(char *str);
BOOL CALLBACK EnumWindowsProc(HWND hwnd, LPARAM lParam);
DWORD WINAPI KeyHookThreadProc(LPVOID lpParameter);
DWORD WINAPI MouseHookThreadProc(LPVOID lpParameter);

DWORD WINAPI ThreadProc(LPVOID lpParameter);
BOOL CALLBACK SetWindowFont(HWND hwndChild, LPARAM lParam);
bool SetupTrayIcon(HWND m_hWnd, HINSTANCE hInstance);
LRESULT CALLBACK CBTProc(int nCode, WPARAM wParam, LPARAM lParam);

void InitNTAPI();
LPCSTR RandomWindowTitle();
BOOL EnableDebugPrivilege();
DWORD GetProcessIDFromName(LPCSTR szName);
bool KillProcess(DWORD dwProcessID, int way);
BOOL SuspendProcess(DWORD dwProcessID, BOOL suspend);
int GetProcessState(DWORD dwProcessID);
#define KILL_FORCE 1
#define KILL_DEFAULT 2
#define Set(dest, source) *(PVOID*)&(dest) = (PVOID)(source) //强行修改不同指针型数据的值

LONG WINAPI GlobalExceptionHandler(EXCEPTION_POINTERS* exceptionInfo);
inline void PrtError(LPCSTR szDes, LRESULT lResult);
inline LPSTR FormatLogTime();

std::string sOutPut;
#define Print(text) sOutPut=sOutPut+FormatLogTime()+text
#define Println(text) Print(text); sOutPut+="\r\n"
#define ge error = GetLastError()
HHOOK kbdHook, mseHook;
HWND hwnd, focus; /* A 'HANDLE', hence the H, or a pointer to our window */
/* This is where all the input to the window goes to */

// ===== 新增代码开始 =====
// 轻量文件日志，便于排查注入问题（%LOCALAPPDATA%\MythwareToolkit\toolkit.log）
static void LogLine(LPCSTR fmt, ...) {
	static CRITICAL_SECTION s_cs;
	static bool s_init = false;
	if (!s_init) { InitializeCriticalSection(&s_cs); s_init = true; }
	char szDir[MAX_PATH] = {};
	DWORD n = GetEnvironmentVariableA("LOCALAPPDATA", szDir, MAX_PATH);
	if (n == 0 || n >= MAX_PATH) { if (!GetTempPathA(MAX_PATH, szDir)) return; }
	size_t len = strlen(szDir);
	if (len > 0 && szDir[len - 1] == '\\') szDir[len - 1] = 0;
	strcat(szDir, "\\MythwareToolkit");
	CreateDirectoryA(szDir, NULL);
	strcat(szDir, "\\toolkit.log");

	EnterCriticalSection(&s_cs);
	FILE* fp = fopen(szDir, "a");
	if (fp) {
		SYSTEMTIME st;
		GetLocalTime(&st);
		fprintf(fp, "[%04d-%02d-%02d %02d:%02d:%02d] ", st.wYear, st.wMonth, st.wDay,
				st.wHour, st.wMinute, st.wSecond);
		va_list ap;
		va_start(ap, fmt);
		vfprintf(fp, fmt, ap);
		va_end(ap);
		fputc('\n', fp);
		fclose(fp);
	}
	LeaveCriticalSection(&s_cs);
}

#define DLL_COUNT 7
#define DLL_RES_BASE 10
typedef struct _DLL_ITEM {
	int   resId;      // 内嵌资源 ID
	LPCSTR name;      // 界面显示名
	LPCSTR file;      // 释放到磁盘后的文件名
	LPCSTR module;    // 目标进程内的模块名（用于判断是否已加载）
	int    ctrlId;    // 对应复选框 ID
} DLL_ITEM;

static DLL_ITEM dllList[DLL_COUNT] = {
	{DLL_RES_BASE + 0, "创建进程报警", "ProcAlert.dll",       "ProcAlert.dll",       2000},
	{DLL_RES_BASE + 1, "禁止创建进程", "BlockCreateProc.dll", "BlockCreateProc.dll", 2001},
	{DLL_RES_BASE + 2, "解除输入锁定", "UnlockInput.dll",     "UnlockInput.dll",     2002},
	{DLL_RES_BASE + 3, "禁止教师监视", "AntiMonitor.dll",     "AntiMonitor.dll",     2003},
	{DLL_RES_BASE + 4, "禁止结束进程", "BlockKill.dll",       "BlockKill.dll",       2004},
	{DLL_RES_BASE + 5, "广播窗口控制", "BroadcastCtrl.dll",   "BroadcastCtrl.dll",   2005},
	{DLL_RES_BASE + 6, "隐藏窗口(反截屏)", "HideCapture.dll", "HideCapture.dll", 2007},
};

static void ToggleDllFeature(int index);
static void RefreshDllStates();
static DWORD g_dwLastDllRetry = 0;
static bool g_bAutoCloseBlackScreen = false;  // 是否启用自动关闭黑屏窗口
static UINT_PTR g_uBlackScreenTimer = 0;     // 定时器ID
// 在全局变量部分添加以下变量
static bool g_bTaskManagerTopmost = false;
static bool g_bBrowserTopmost = false;
static HANDLE hTaskManagerThread = NULL;
static HANDLE hBrowserThread = NULL;

// 添加线程函数
DWORD WINAPI SetTaskManagerTopmostThread(LPVOID lpParameter) {
	while (g_bTaskManagerTopmost) {
		HWND hTaskMgr = FindWindow("TaskManagerWindow", NULL);
		if (hTaskMgr) {
			SetWindowPos(hTaskMgr, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
		}
		Sleep(100); // 每100毫秒检查一次
	}
	return 0;
}

DWORD WINAPI SetBrowserTopmostThread(LPVOID lpParameter) {
	while (g_bBrowserTopmost) {
		// 粗暴地遍历所有窗口，找到浏览器就置顶
		HWND hwnd = GetTopWindow(NULL);
		while (hwnd != NULL) {
			DWORD pid = 0;
			GetWindowThreadProcessId(hwnd, &pid);
			
			// 获取进程名
			HANDLE hProcess = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
			if (hProcess) {
				char exeName[MAX_PATH] = {0};
				if (GetModuleFileNameExA(hProcess, NULL, exeName, MAX_PATH)) {
					// 匹配常见浏览器进程名
					char* p = strrchr(exeName, '\\');
					if (p) p++;
					else p = exeName;
					
					if (_stricmp(p, "chrome.exe") == 0 ||
						_stricmp(p, "msedge.exe") == 0 ||
						_stricmp(p, "firefox.exe") == 0 ||
						_stricmp(p, "iexplore.exe") == 0) 
					{
						// 找到浏览器窗口就置顶
						SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
					}
				}
				CloseHandle(hProcess);
			}
			hwnd = GetNextWindow(hwnd, GW_HWNDNEXT);
		}
		Sleep(100); // 每100毫秒检查一次
	}
	return 0;
}

static BOOL CALLBACK CancelBrowserTopmostProc(HWND hwnd, LPARAM lParam) {
	DWORD windowPid;
	GetWindowThreadProcessId(hwnd, &windowPid);
	if (windowPid == (DWORD)lParam && IsWindowVisible(hwnd)) {
		SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
	}
	return TRUE;
}
// ===== 新增代码结束 =====

LPCSTR MythwareFilename = "StudentMain.exe";//把这个改成别的便可以“兼容”更多电子教室
//dll注入功能除广播窗口控制为极域特有，其他功能也可“兼容”更多电子教室
HWND hBdCst;
//LONG fullScreenStyle = WS_POPUP | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, windowingStyle = fullScreenStyle | WS_OVERLAPPEDWINDOW ^ WS_OVERLAPPED;
NOTIFYICONDATA icon;
HMENU hMenu;//托盘菜单
int width = 528, height = 330, w, h, mwSts;
bool asking = false, ask = false, closingProcess = false;
DWORD error = -1;//用于调试
POINT p, pt;
HWND BtAbt, BtKmw, TxOut, TxLnk, BtTop, BtCur, BtKbh, BtSnp, BtWnd;
LPCSTR helpText = "极域工具包 v1.3-Modernized\n\
原作者:小流汗黄豆 | 改进者:Cheat_seal\n\
原作者交流群 828869154（进群请注明极域工具包）\n\
额外功能：\n\
1. 广播窗口挡住了屏幕？按 Esc 一键在全屏置顶 / 窗口非置顶之间切换（需勾选“广播窗口控制”）\n\
2. 当鼠标移至屏幕左上角/右上角时，可以选择最小化/关闭焦点窗口（你也可以关闭此功能）\n\
3. 最小化时隐藏到任务栏托盘，左键双击打开主界面，右键单击调出菜单\n\
4. 解禁工具可解禁Chrome和Edge的小游戏；若提示设置失败，可能是无权限或指定注册表键值不存在，在此情况下，通常本身就无需解禁\n\
5. “解除输入锁定”除了拦截 API，还会自己挂低级键盘钩子并把按键以注入方式重发，破解极域已经挂好的钩子；如仍无效，重新勾选一次即可\n\
6. 启动时附加-s或/s命令行可以System权限启动\n\
7. v1.3 起不再注册任何系统级热键（旧的 Alt+C / Alt+W / Alt+B 已取消），全部改成界面按钮操作\n\
8. 隐藏窗口(反截屏)：开启后教师端只能看到桌面壁纸与桌面图标，看不到本机运行的程序窗口（默认开启）\n\
9. 目前已知的BUG:在Windows7无法从程序启动MeltdownDFC和crdisk；过于频繁的操作可能导致程序崩溃；以System权限运行浏览器将导致未知问题；极域重启后dll会自动重新注入";
HANDLE thread/*用来刷新置顶，用Timer会有bug*/, mouHook/*解鼠标锁*/, keyHook/*解键盘锁*/;
UINT WM_TASKBAR;
struct MW_INFO{
	HWND hwndOfBoardcast;
	DWORD pid;
	bool bNotResponding;
};
struct{ //重新实现VB的随机数功能
	int m_rndSeed = 327680;
	void Randomize(double Number){
		int num = m_rndSeed, num2;
		unsigned char bytes[sizeof(double)];
		memcpy(bytes, &Number, sizeof(double));
		memcpy(&num2, bytes + 4, sizeof(int));
		num2 = ((num2 & 65535) ^ (num2 >> 16)) << 8;
		num = (num & -16776961) | num2;
		m_rndSeed = num;
	}
	float Rnd(){
		return Rnd(1.f);
	}
	float Rnd(float Number){
		int num = m_rndSeed;
		if ((double)Number != 0.0){
			if ((double)Number < 0.0)
			{
				num = *(int*)(&Number);
				long long num2 = (long long)num & (long long)((unsigned long long)(-1));
				num = (int)((num2 + (num2 >> 24)) & 16777215L);
			}
			num = (int)(((long long)num * 1140671485L + 12820163L) & 16777215L);
		}
		m_rndSeed = num;
		return (float)num / 16777216.f;
	}
} VBMath;

LRESULT CALLBACK WndProc(HWND hwnd, UINT Message, WPARAM wParam, LPARAM lParam) {
	switch (Message) {
		case WM_CREATE: {
		//获取系统版本号
		OSVERSIONINFO vi = {sizeof(OSVERSIONINFO)};
		GetVersionEx(&vi);
		SYSTEM_INFO si = {};
		GetNativeSystemInfo(&si);
		char szVersion[BUFSIZ] = {};
		sprintf(szVersion, "系统版本：%u.%u.%u %d-bit\n程序版本：%s %d-bit\n",
				vi.dwMajorVersion, vi.dwMinorVersion, vi.dwBuildNumber, (si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64 || si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_IA64) ? 64 : 32, 
				"1.2.2-patch", sizeof(PVOID)*8);
		sOutPut += szVersion;
		EnableDebugPrivilege();//提权
		w = GetSystemMetrics(SM_CXSCREEN) - 1;//屏幕宽度（注意比实际可达到的坐标多1）
		h = GetSystemMetrics(SM_CYSCREEN) - 1;//屏幕高度
		WM_TASKBAR = RegisterWindowMessage("TaskbarCreated");//任务栏创建事件
		thread = CreateThread(NULL, 0, ThreadProc, NULL, 0, NULL);//置顶窗口
		keyHook = CreateThread(NULL, 0, KeyHookThreadProc, NULL, CREATE_SUSPENDED, NULL);//键盘锁
		mouHook = CreateThread(NULL, 0, MouseHookThreadProc, NULL, CREATE_SUSPENDED, NULL);//鼠标锁
		SetTimer(hwnd, 1, 1000, NULL); //检测鼠标左上角
		SetTimer(hwnd, 2, 2000, NULL); //检测极域状态、更新标题
		HINSTANCE hi = ((LPCREATESTRUCT) lParam)->hInstance;
		TxLnk = CreateWindow("SysLink", "极域工具包 <a href=\"https://github.com/BengbuGuards/MythwareToolkit\">GitHub</a>", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 8, 8, 120, 20, hwnd, HMENU(1001), hi, NULL);
		BtAbt = CreateWindow(WC_BUTTON, "关于/帮助", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 166, 3, 90, 30, hwnd, HMENU(1002), hi, NULL);
		//获取密码
		char str[BUFSIZ] = {};
		LPCSTR psd;
		if (!GetMythwarePasswordFromRegedit(str))
			psd = "获取密码失败";
		else psd = str;
		CreateWindowEx(WS_EX_CLIENTEDGE, WC_EDIT, psd, WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_READONLY, 8, 36, 248, 20, hwnd, HMENU(1003), hi, NULL);
		CreateWindow(WC_BUTTON, "杀掉学生机房管理助手", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,  8, 64, 248, 50, hwnd, HMENU(1013), hi, NULL);
		BtKmw = CreateWindow(WC_BUTTON, "杀掉极域", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_SPLITBUTTON, 8, 122, 248, 50, hwnd, HMENU(1004), hi, NULL);
		TxOut = CreateWindow(STATUSCLASSNAME, "等待操作", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hwnd, HMENU(1005), hi, NULL);
		int pts[2] = {352, -1};
		SendMessage(TxOut, SB_SETPARTS, WPARAM(2), LPARAM(pts));
		CreateWindow(WC_BUTTON, "解除禁用工具", WS_CHILD | WS_VISIBLE | BS_GROUPBOX, 264, 8, 248, 98, hwnd, NULL, hi, NULL);
		CreateWindow(WC_BUTTON, "一键解禁系统程序", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 272, 28, 112, 30, hwnd, HMENU(1007), hi, NULL);
		CreateWindow(WC_BUTTON, "解除极域网络限制", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 272, 66, 112, 30, hwnd, HMENU(1008), hi, NULL);
		CreateWindow(WC_BUTTON, "解除极域U盘限制", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 392, 66, 112, 30, hwnd, HMENU(1009), hi, NULL);
		CreateWindow(WC_BUTTON, "重启资源管理器", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 392, 28, 112, 30, hwnd, HMENU(1010), hi, NULL);
		CreateWindow(WC_BUTTON, "广播窗口化", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON | WS_DISABLED, 264, 112, 120, 30, hwnd, HMENU(1014), hi, NULL);
		CreateWindow(WC_BUTTON, "重置助手密码(&P)", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 392, 112, 120, 30, hwnd, HMENU(1015), hi, NULL);
		CreateWindow(WC_BUTTON, "MeltdownDFC", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 264, 150, 120, 22, hwnd, HMENU(1019), hi, NULL);
		CreateWindow(WC_BUTTON, "crdisk", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 392, 150, 120, 22, hwnd, HMENU(1020), hi, NULL);
		
		// ===== 新增代码开始 =====
		// 添加DLL注入功能分组框
		CreateWindow(WC_BUTTON, "DLL注入功能", WS_CHILD | WS_VISIBLE | BS_GROUPBOX, 8, 192, 504, 80, hwnd, NULL, hi, NULL);
		
		// DLL 功能复选框（DLL 已内嵌在本程序中，无需 dlls 目录）
		CreateWindow(WC_BUTTON, "创建进程报警", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 16, 212, 120, 20, hwnd, HMENU(2000), hi, NULL);
		CreateWindow(WC_BUTTON, "禁止创建进程", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 140, 212, 120, 20, hwnd, HMENU(2001), hi, NULL);
		CreateWindow(WC_BUTTON, "解除输入锁定(&M)", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 264, 212, 120, 20, hwnd, HMENU(2002), hi, NULL);
		CreateWindow(WC_BUTTON, "禁止教师监视", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 388, 212, 120, 20, hwnd, HMENU(2003), hi, NULL);
		CreateWindow(WC_BUTTON, "禁止结束进程", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 16, 236, 120, 20, hwnd, HMENU(2004), hi, NULL);
		CreateWindow(WC_BUTTON, "广播窗口控制", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 140, 236, 120, 20, hwnd, HMENU(2005), hi, NULL);
		CreateWindow(WC_BUTTON, "隐藏窗口(反截屏)", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 388, 236, 120, 20, hwnd, HMENU(2007), hi, NULL);
		// 默认勾选：解除输入锁定 / 广播窗口控制 / 隐藏窗口；禁止教师监视默认关闭
		SendMessage(GetDlgItem(hwnd, 2002), BM_SETCHECK, BST_CHECKED, 0);
		SendMessage(GetDlgItem(hwnd, 2005), BM_SETCHECK, BST_CHECKED, 0);
		SendMessage(GetDlgItem(hwnd, 2007), BM_SETCHECK, BST_CHECKED, 0);

		HWND hCheckBlackScreen = CreateWindow(WC_BUTTON, "黑屏窗口控制", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 264, 236, 120, 20, hwnd, HMENU(2006), hi, NULL);
		SendMessage(hCheckBlackScreen, BM_SETCHECK, BST_CHECKED, 0);
		SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(2006, BN_CLICKED), (LPARAM)hCheckBlackScreen);		// ===== 新增代码结束 =====
		
		BtWnd = CreateWindow(WC_BUTTON, "启用鼠标监测弹窗", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 385, 176, 130, 18, hwnd, HMENU(1012), hi, NULL);
		BtSnp = CreateWindow(WC_BUTTON, "防止截屏", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX | (IsWindows7OrGreater() ? 0 : WS_DISABLED), 309, 176, 65, 18, hwnd, HMENU(1011), hi, NULL);
		SendMessage(BtSnp, BM_SETCHECK, BST_CHECKED, 0);
		SendMessage(hwnd, WM_COMMAND, 1011, 0);
		BtTop = CreateWindow(WC_BUTTON, "置顶此窗口", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 8, 176, 77, 18, hwnd, HMENU(1016), hi, NULL);
		SendMessage(BtTop, BM_SETCHECK, BST_CHECKED, 0);
		BtCur = CreateWindow(WC_BUTTON, "解除鼠标限制", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 95, 176, 107, 18, hwnd, HMENU(1017), hi, NULL);
		BtKbh = CreateWindow(WC_BUTTON, "解键盘锁", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 213, 176, 85, 18, hwnd, HMENU(1018), hi, NULL);
		
		HFONT hFont = NULL;
		NONCLIENTMETRICS info;
		info.cbSize = sizeof(NONCLIENTMETRICS);
		if (SystemParametersInfo (SPI_GETNONCLIENTMETRICS, 0, &info, 0)) {
			hFont = CreateFontIndirect ((LOGFONT*)&info.lfMessageFont);
		}//取系统默认字体
		EnumChildWindows(hwnd, SetWindowFont, LPARAM(hFont));
		SetupTrayIcon(hwnd, hi);
		HMENU sys = GetSystemMenu(hwnd, FALSE);//系统菜单
		AppendMenu(sys, MF_STRING, 2, "显示上一个错误(&E)");
		AppendMenu(sys, MF_STRING, 4, "显示程序日志(&L)");
		AppendMenu(sys, MF_STRING, 3, "启动任务管理器(&T)");
		AppendMenu(sys, MF_STRING, 5, "启动默认浏览器(&I)");
		// EnableMenuItem(sys, SC_CLOSE, MF_BYCOMMAND | MF_GRAYED);
		DrawMenuBar(hwnd);
		focus = GetDlgItem(hwnd, 1013);
		SetFocus(focus);
		SendMessage(hwnd, WM_TIMER, WPARAM(2), 0);
		//卸载极域进程终止hook
		HMODULE hook = NULL;
		if (sizeof(PVOID) == 8)hook = GetModuleHandle("LibTDProcHook64.dll");
		else hook = GetModuleHandle("LibTDProcHook32.dll");
		if (hook)FreeModule(hook);
		// v1.3：启动后提醒使用方法，尤其是取消/恢复广播置顶的快捷键
		MessageBox(hwnd,
			"欢迎使用极域工具包 v1.3\n\n"
			"· 主界面上的勾选项就是功能开关：勾上生效，取消即关闭。\n"
			"· 广播窗口挡住屏幕时：按【Esc】在全屏置顶 / 窗口非置顶之间切换（需勾选“广播窗口控制”）。\n"
			"· 鼠标移到屏幕左上角 / 右上角，可以最小化 / 关闭当前窗口。\n"
			"· 最小化后程序在任务栏托盘，双击图标重新打开。\n"
			"· 启动时加 -s 参数可以用 System 权限运行。",
			"极域工具包 v1.3 使用提示", MB_ICONINFORMATION | MB_OK);
		break;
	}
		case WM_INITMENU: { //双击图标默认最小化
			HMENU sys = GetSystemMenu(hwnd, FALSE);
			SetMenuDefaultItem(sys, SC_MINIMIZE, 0);
			break;
		}
		case WM_COMMAND: {
			switch (LOWORD(wParam)) {
				case 1002: {
				MessageBox(NULL, helpText, "关于/帮助", MB_OK | MB_ICONINFORMATION);
				break;
			}
				case 1004: {
					if (mwSts != 2) {
						if (KillProcess(GetProcessIDFromName(MythwareFilename), KILL_FORCE)) {
							SetWindowText(TxOut, "执行成功");
							Sleep(30);
							SendMessage(hwnd, WM_TIMER, WPARAM(2), 0);
						} else {
							ge;
							SetWindowText(TxOut, "执行失败");
						}
					} else { //降权启动极域
						HKEY retKey;//先读取极域路径
						char szPath[MAX_PATH * 2];
						LONG ret = RegOpenKeyEx(HKEY_LOCAL_MACHINE, "SOFTWARE\\TopDomain\\e-Learning Class Standard\\1.00", 0, KEY_QUERY_VALUE | KEY_WOW64_32KEY, &retKey);
						if (ret != ERROR_SUCCESS) {
							ge;
							SetWindowText(TxOut, "读取路径失败");
							RegCloseKey(retKey);
							break;
						}
						DWORD dataLong = MAX_PATH * 2, type = REG_SZ;
						ret = RegQueryValueEx(retKey, "TargetDirectory", 0, &type, LPBYTE(szPath), &dataLong);
						RegCloseKey(retKey);
						
						if (ret != ERROR_SUCCESS) {
							ge;
							SetWindowText(TxOut, "读取路径失败");
							break;
						}
						HWND hwnd = FindWindow("Shell_TrayWnd", NULL);//有这个类名的窗口一定隶属于explorer.exe
						DWORD pid;
						GetWindowThreadProcessId(hwnd, &pid);//反查出窗口PID
						HANDLE handle = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, pid);
						if (!handle) {
							SetWindowText(TxOut, "请先启动资源管理器");
							break;
						}
						HANDLE token;
						OpenProcessToken(handle, TOKEN_DUPLICATE, &token);//取得token
						DuplicateTokenEx(token, MAXIMUM_ALLOWED, NULL, SecurityIdentification, TokenPrimary, &token);
						STARTUPINFO si = {};//必要的一些参数......
						PROCESS_INFORMATION pi = {};
						si.cb = sizeof(STARTUPINFO);
						si.dwFlags = STARTF_USESHOWWINDOW;
						si.wShowWindow = SW_SHOW;
						BOOL bResult = CreateProcessAsUser(token, strcat(szPath, MythwareFilename), NULL, NULL, NULL,
														   FALSE, CREATE_NEW_PROCESS_GROUP | NORMAL_PRIORITY_CLASS, NULL, NULL, &si, &pi); //启动极域
						if (bResult) {
							SetWindowText(TxOut, "启动成功");
							CloseHandle(pi.hProcess);
							CloseHandle(pi.hThread);
						} else {
							ge;
							SetWindowText(TxOut, "启动失败");
						}
						
						CloseHandle(handle);
						CloseHandle(token);
						SendMessage(hwnd, WM_TIMER, WPARAM(2), 0);
					}
					break;
				}
				case 1007: {
					BYTE cStatus = 0;
					HKEY retKey;
					LONG ret;
					DWORD value = 0, out = 0, cb;
					char szPath[BUFSIZ], outputBuf[BUFSIZ];
					
					std::string sMsg = "操作完成。已解禁的项目有：";
					
					//要置为0的项目
					static const std::pair<LPCSTR, std::vector<std::pair<LPCSTR, LPCSTR>>> paths[] = {
						{"SOFTWARE\\Policies\\Microsoft\\Windows\\System", {{"DisableCMD","命令提示符"}}},
						{"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System", {
							{"DisableRegistryTools", "注册表编辑器"},
							{"DisableTaskMgr", "任务管理器"},
							{"DisableLockWorkstation", "锁定账户"},
							{"DisableChangePassword", "修改密码"},
							{"DisableSwitchUserOption", "切换用户"},}},
						{"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\Explorer", {
							{"NoRun", "Win+R运行"},
							{"RestrictRun", "程序运行限制"},
							{"NoLogOff", "注销"},
							{"StartMenuLogOff", "开始菜单注销按钮"},
							{"NoTrayContextMenu", "任务栏右键菜单"}}},
						{"SOFTWARE\\Policies\\Microsoft\\MMC", {{"RestrictToPermittedSnapins", "微软管理控制台"}}}
					};
					for (auto p:paths){
						RegOpenKeyEx(HKEY_CURRENT_USER, p.first, 0, KEY_QUERY_VALUE | KEY_SET_VALUE | KEY_WOW64_32KEY, &retKey);
						for (auto v:p.second){
							ret = RegQueryValueEx(retKey, v.first, 0, NULL, (BYTE*)&out, &cb);
							if (out){
								ret &= RegSetValueEx(retKey, v.first, 0, REG_DWORD, (CONST BYTE*)&value, sizeof(DWORD));
								if (ret == ERROR_SUCCESS) {
									cStatus = 1;
									sprintf(outputBuf, "解禁%s成功", v.second);
									Println(outputBuf);
									sMsg += v.second; sMsg += "、";
								}
							}
						}
						RegCloseKey(retKey);
					}
					
					//要删掉的映像劫持项目
					static const std::pair<LPCSTR, LPCSTR> images[] = {
						{"taskkill.exe","taskkill"},
						{"ntsd.exe", "ntsd"},
						{"sidebar.exe", "Win7桌面侧栏"},
						{"Chess.exe", "Win7象棋（Chess Titans）"},
						{"FreeCell.exe", "Win7空当接龙"},
						{"Hearts.exe", "Win7红心大战"},
						{"Minesweeper.exe", "扫雷（Minesweeper.exe）"},
						{"PurblePlace.exe", "Win7 Purble Place"},
						{"Mahjong.exe", "Win7麻将（Mahjong Titans）"},
						{"SpiderSolitaire.exe", "Win7蜘蛛纸牌"},
						{"bckgzm.exe", "Internet双陆棋"},
						{"chkrzm.exe", "Internet跳棋"},
						{"shvlzm.exe", "Internet黑桃王"},
						{"Solitaire.exe", "Win7纸牌"},
						{"winmine.exe", "扫雷（winmine.exe）"},
						{"Magnify.exe", "放大镜"},
						{"QQPCTray.exe", "QQPCTray"}
					};
					for (std::pair<LPCSTR, LPCSTR> p:images){
						strcpy(szPath, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Image File Execution Options\\");
						strcat(szPath, p.first);
						RegOpenKeyEx(HKEY_LOCAL_MACHINE, szPath, 0, KEY_SET_VALUE | KEY_WOW64_32KEY, &retKey);
						ret = RegDeleteValue(retKey, "debugger");
						if (ret == ERROR_SUCCESS) {
							sprintf(outputBuf, "解禁%s成功", p.second);
							Println(outputBuf);
							sMsg += p.second; sMsg += "、";
							cStatus = 1;
						}
						RegCloseKey(retKey);
					}
					
					//要删掉的项目（恢复默认)
					static const std::pair<LPCSTR, std::vector<std::pair<LPCSTR, LPCSTR>>> deletePaths[] = {
						{"SOFTWARE\\Policies\\Google\\Chrome", {{"AllowDinosaurEasterEgg","Chrome恐龙游戏"}}},
						{"SOFTWARE\\Policies\\Microsoft\\Edge", {
							{"AllowSurfGame", "Edge冲浪游戏"},
							{"WebWidgetAllowed", "Edge桌面栏"},
							{"DisableLockWorkstation", "锁定账户"}}},
						{"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon", {{"AllowMultipleTSSessions","多终端服务会话"}}},
						{"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System", {{"HideFastUserSwitching","快速用户切换"}}},
					};
					for (auto p:deletePaths){
						RegOpenKeyEx(HKEY_LOCAL_MACHINE, p.first, 0, KEY_SET_VALUE | KEY_WOW64_32KEY, &retKey);
						for (auto v:p.second){
							ret = RegDeleteValue(retKey, v.first);
							if (ret == ERROR_SUCCESS) {
								cStatus = 1;
								sprintf(outputBuf, "解禁%s成功", v.second);
								Println(outputBuf);
								sMsg += v.second; sMsg += "、";
							}
						}
						RegCloseKey(retKey);
					}
					RegOpenKeyEx(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced", 0, KEY_SET_VALUE | KEY_WOW64_32KEY, &retKey);
					ret = RegDeleteValue(retKey, "ShowTaskViewButton");
					if (ret == ERROR_SUCCESS) {
						Println("解禁任务视图按钮成功");
						sMsg += "任务视图按钮、";
						cStatus = 1;
					}
					RegCloseKey(retKey);
					RegOpenKeyEx(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control\\Keyboard Layout", 0, KEY_SET_VALUE | KEY_WOW64_32KEY, &retKey);
					ret = RegDeleteValue(retKey, "Scancode Map");
					if (ret == ERROR_SUCCESS) {
						Println("清除键盘映射成功");
						sMsg += "Tab键（键盘重映射）、";
						cStatus = 1;
					}
					RegCloseKey(retKey);
					SetWindowText(TxOut, "设置成功");
					if (cStatus){
						sMsg.pop_back(), sMsg.pop_back(); sMsg += "。";
						sMsg += "建议重启资源管理器应用一些功能；若要恢复Tab键，必须注销重新登录。";
						MessageBox(hwnd, sMsg.c_str(), "说明", MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND);
					}
					break;
				}
				case 1008: {
					//TODO: 检验多种状况
					//发送终止指令
					HANDLE hNetFilter = CreateFile("\\\\.\\TDNetFilter", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
					if(!GetLastError()){
						DeviceIoControl(hNetFilter, 0x120014, NULL, 0, NULL, 0, NULL, 0);
						PrtError("解除网络限制：发送终止指令", GetLastError());
						CloseHandle(hNetFilter);
					} else PrtError("解除网络限制：打开网络驱动", GetLastError());
					//杀掉网关服务及其守护进程
					bool bStateM = KillProcess(GetProcessIDFromName("MasterHelper.exe"),KILL_DEFAULT);
					bool bStateG = KillProcess(GetProcessIDFromName("GATESRV.exe"),KILL_DEFAULT);
					std::string text = "解除网络限制：停止相关进程";
					Println(text + ((bStateM && bStateG) ? "成功" : "失败"));
					//停止网络过滤驱动
					SC_HANDLE sc = OpenSCManager(NULL, NULL, SC_MANAGER_CONNECT);
					SC_HANDLE hFilt = OpenService(sc, "TDNetFilter", SERVICE_STOP | DELETE);
					SERVICE_STATUS ss = {};
					bStateM = ControlService(hFilt, SERVICE_CONTROL_STOP, &ss);
					DeleteService(hFilt);
					CloseServiceHandle(sc);
					CloseServiceHandle(hFilt);
					text = "解除网络限制：停止限网驱动";
					Println(text + (bStateM ? "成功" : "失败"));
					SetWindowText(TxOut, "设置完成");
					break;
				}
				case 1009: {
					HHOOK hCBTHook = SetWindowsHookEx(WH_CBT, CBTProc, NULL, GetCurrentThreadId());
					int id = MessageBox(hwnd, "请选择关闭USB锁的模式！\n软解禁：向过滤端口发送停止请求\n硬解禁：直接删除过滤驱动，软解禁方案无效时使用！", "USB Setting", MB_YESNOCANCEL | MB_ICONQUESTION | MB_SETFOREGROUND);
					UnhookWindowsHookEx(hCBTHook);
					if (id == IDYES) {//LibTDUsbHook10.dll
						//连接过滤端口（TDUsbFilterInit）
						HANDLE hPort = NULL;
						HRESULT hResult = FilterConnectCommunicationPort(L"\\TDFileFilterPort", 0, NULL, 0, NULL, &hPort);
						if(hResult || hPort <= (HANDLE)0 || GetLastError()){
							error = hResult & 0x0000FFFF;
							SetWindowText(TxOut, "设置失败");
							break;
						}
						//发送消息（TDUsbFiltFree）
						int lpInBuffer[4] = {8, 0, 0, 0}; // [esp+0h] [ebp-10h] BYREF
						//memset(&lpInBuffer[1], 0, 12);
						//lpInBuffer[0] = 8;
						hResult = FilterSendMessage(hPort, lpInBuffer, 16/*0x10u*/, NULL, 0, NULL);
						ge;
						//关闭句柄（TDUsbFilterDone）
						CloseHandle(hPort);
						SetWindowText(TxOut, !hResult ? "设置完成" : "设置失败");
					} else if (id == IDNO) {
						SC_HANDLE sc = OpenSCManager(NULL, NULL, SC_MANAGER_CONNECT);
						SC_HANDLE hFilt = OpenService(sc, "TDFileFilter", SERVICE_STOP | DELETE);
						SERVICE_STATUS ss = {};
						if(ControlService(hFilt, SERVICE_CONTROL_STOP, &ss))
							SetWindowText(TxOut, "设置成功");
						else{
							ge;
							SetWindowText(TxOut, "设置失败");
						}
						DeleteService(hFilt);
						CloseServiceHandle(sc);
						CloseServiceHandle(hFilt);
					}
					break;
				}
				case 1010: {
					HWND hwnd = FindWindow("Shell_TrayWnd", NULL);//有这个类名的窗口一定隶属于explorer.exe
					DWORD pid;
					GetWindowThreadProcessId(hwnd, &pid);//反查出窗口PID
					if (pid == 0 || hwnd == NULL) { //资源管理器没在运行
						WinExec("explorer.exe", SW_SHOW);//先直接运行，系统检测到explorer.exe是系统权限会自动重启它以降权（否则权限被继承，出现奇妙问题）
						break;
						//pid = GetProcessIDFromName("explorer.exe");
					}
					HANDLE handle = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
					if (TerminateProcess(handle, 2))//退出码为2
						SetWindowText(TxOut, "执行成功");
					else {
						ge;
						SetWindowText(TxOut, "执行失败");
					}
					CloseHandle(handle);
					break;
				}
				case 1013: {
					char version[6] = {};//考虑极端值如6.9.5
					HKEY retKey;
					LONG ret = RegOpenKeyEx(HKEY_LOCAL_MACHINE, "SOFTWARE\\WOW6432Node\\ZM软件工作室\\学生机房管理助手", 0, KEY_QUERY_VALUE | KEY_WOW64_32KEY, &retKey);
					DWORD size = sizeof(version);
					RegQueryValueEx(retKey, "Version", NULL, NULL, (LPBYTE)&version, &size);
					RegCloseKey(retKey);
					if (ret != ERROR_SUCCESS) {
						ge;
						SetWindowText(TxOut, "执行失败，可能未安装学生机房管理助手");
						break;
					}
					std::string sLog = "机房助手版本：";
					sLog += version;
					sLog += "\nprozs.exe进程名：";
					//取时间用于计算prozs.exe的随机进程名
					SYSTEMTIME time;
					GetLocalTime(&time);
					int n3 = time.wMonth + time.wDay;
					int n4, n5, n6;
					DWORD prozsPid;
					if (version[0] == '9' && version[2] >= '0' || version[0] == '1' && version[1] == '0'){
						//以下为9.x、10.x版本逻辑（目前可验证版本：10.1）
						//新版使用固定算法，但是依然可以确定在[107, 118]范围内
						char name[10] = {};
						VBMath.Randomize(double(time.wMonth * time.wDay));
						long long n = round(double(VBMath.Rnd()) * 300000.f + 1.f);
						for(int i = 4; i >= 0; i--){
							name[i] = char(n % 10L + 107L);
							n /= 10L;
						}
						prozsPid = GetProcessIDFromName(strcat(name, ".exe"));
						if (!prozsPid){
							PROCESSENTRY32 pe;
							pe.dwSize = sizeof(PROCESSENTRY32);
							HANDLE hSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
							if (Process32First(hSnapshot, &pe)) {
								do {
									//筛选长度为大于等于4（9.x）的进程名（不包含末尾“.exe”）
									size_t uImageLength = strlen(pe.szExeFile);
									if (uImageLength >= 8) {
										for (char* n7 = pe.szExeFile; *n7 != '.'; n7++) {
											//f-v之间
											if (!(*n7 >= 102 && *n7 <= 118))goto IL_13A;
										}
										if(!_stricmp(pe.szExeFile, "smss.exe"))goto IL_13A;//特判，这是“Windows 会话管理器”
										if(!_stricmp(pe.szExeFile, "sihost.exe"))goto IL_13A;//“Shell Infrastructure Host”
										if(!_stricmp(pe.szExeFile, "spoolsv.exe"))goto IL_13A;//“后台处理程序子系统应用”
										sLog += pe.szExeFile;
										prozsPid = pe.th32ProcessID;
										break;
									}
									IL_13A:;
								} while (Process32Next(hSnapshot, &pe));
							}
							CloseHandle(hSnapshot);
						} else sLog += name;
					} else if (version[0] == '7' &&version[2] >= '5') {
						//以下为7.5、7.8版本逻辑
						PROCESSENTRY32 pe;
						pe.dwSize = sizeof(PROCESSENTRY32);
						HANDLE hSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
						if (Process32First(hSnapshot, &pe)) {
							do {
								//筛选长度为10（7.5）或大于等于4（7.8）的进程名（不包含末尾“.exe”）
								size_t uImageLength = strlen(pe.szExeFile);
								if ((version[2] == '5')?(uImageLength == 14):(uImageLength >= 8)) {
									//遍历字符
									for (char* n7 = pe.szExeFile; *n7 != '.'; n7++) {
										//符不符合d-m之间
										if (!(*n7 >= 100 && *n7 <= 109))goto IL_226;
									}
									//就是你！
									sLog += pe.szExeFile;
									prozsPid = pe.th32ProcessID;
									break;
								}
								IL_226:;
							} while (Process32Next(hSnapshot, &pe));
						}
						CloseHandle(hSnapshot);
					} else if (version[0] == '7' && version[2] == '4') {
						//以下为7.4版本逻辑
						char c1, c2, c3, c4;
						n3 = time.wMonth * time.wDay, n4 = n3 % 7, n5 = n3 % 5, n6 = n3 % 3;
						int n = n3 % 9;
						if (n3 % 2 == 0)
							c1 = 108 + n4,  c2 = 75 + n,  c3 = 98 + n5,  c4 = 65 + n6;
						else
							c1 = 98 + n,  c2 = 65 + n4,  c3 = 108 + n5,  c4 = 75 + n6;
						char c[5] = {c1, c2, c3, c4, '\0'};
						sLog += c;
						prozsPid = GetProcessIDFromName(strcat(c, ".exe"));
					} else if (version[0] == '7' && version[2] == '2') {
						char c1, c2, c3, c4;
						//以下为7.2版本逻辑
						n4 = n3 % 7, n5 = n3 % 9, n6 = n3 % 5;
						if (n3 % 2 != 0)
							c1 = 103 + n5,  c2 = 111 + n4,  c3 = 107 + n6,  c4 = 48 + n4;
						else 
							c1 = 97 + n4,   c2 = 109 + n5,  c3 = 101 + n6,  c4 = 48 + n5;
						char c[5] = {c1, c2, c3, c4, '\0'};
						sLog += c;
						prozsPid = GetProcessIDFromName(strcat(c, ".exe"));
					} else {
						//以下为7.2版本之前的逻辑
						n4 = n3 % 3 + 3, n5 = n3 % 4 + 4;
						char c[10] = {'p'};
						if (n3 % 2 != 0)
							c[1] = n5 + 102, c[2] = n4 + 98;
						else
							c[1] = n4 + 99,  c[2] = n5 + 106;
						sLog += c;
						sLog += "（使用7.2前的逻辑）";
						prozsPid = GetProcessIDFromName(strcat(c, ".exe"));
					}
					Println(sLog);
					KillProcess(prozsPid, KILL_DEFAULT);
					KillProcess(GetProcessIDFromName("prozs.exe"), KILL_DEFAULT);
					KillProcess(GetProcessIDFromName("przs.exe"), KILL_DEFAULT); //新版prozs的名字
					KillProcess(GetProcessIDFromName("jfglzs.exe"), KILL_DEFAULT);
					//停止zmserv服务防止关机
					SC_HANDLE sc = OpenSCManager(NULL, NULL, SC_MANAGER_CONNECT);
					SC_HANDLE zm = OpenService(sc, "zmserv", SERVICE_STOP);
					SERVICE_STATUS ss = {};
					ControlService(zm, SERVICE_CONTROL_STOP, &ss);
					CloseServiceHandle(sc);
					CloseServiceHandle(zm);
					KillProcess(GetProcessIDFromName("zmserv.exe"), KILL_DEFAULT);
					SetWindowText(TxOut, "执行成功");
					break;
				}
				case 1011: {
					LRESULT check = SendMessage(BtSnp, BM_GETCHECK, 0, 0);
					if (check == BST_CHECKED)
						SetWindowDisplayAffinity(hwnd, WDA_EXCLUDEFROMCAPTURE);
					else
						SetWindowDisplayAffinity(hwnd, WDA_NONE);
					break;
				}
				case 1012: {
					LRESULT check = SendMessage(BtWnd, BM_GETCHECK, 0, 0);
					ask = check == BST_CHECKED;
					break;
				}
				case 1014: {
					//找到工具条
					HWND menuBar = FindWindowEx(hBdCst, NULL, "AfxWnd80u", NULL);
					/*//显示工具条
					ShowWindow(menuBar, SW_SHOWDEFAULT);
					SetWindowPos(menuBar, HWND_TOP, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE);
					//隐藏工具条
					ShowWindow(menuBar, SW_NORMAL);
					SetWindowPos(menuBar, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE);*/
					//解禁全屏按钮
					//EnableWindow(GetDlgItem(menuBar, 1004),FALSE);
					//模拟点击
					LONG lStyle = GetWindowLong(hBdCst, GWL_STYLE);
					BOOL bWindowing = lStyle & (WS_CAPTION | WS_SIZEBOX);
					PostMessage(hBdCst, WM_COMMAND, MAKEWPARAM(1004, BM_CLICK), 0);
					SetWindowText(TxOut, bWindowing ? "全屏化完成" : "窗口化完成");
					SendMessage(hwnd, WM_TIMER, WPARAM(2), 0);
					break;
				}
				case 1015: {//TODO: 拆分为新窗口
					if (MessageBox(hwnd, "你是否要将学生机房管理助手的密码设成12345678？仅7.1-9.98版本有效，该操作不可逆！！(高版本的机房助手可能会蓝屏，慎重）", "警告", MB_YESNO | MB_ICONWARNING) == IDYES) {
						std::string c = "8a29cc29f5951530ac69f4";//貌似9.9x之后新版是8a29cc29f5951530ac69
						HKEY retKey;
						LONG ret = RegOpenKeyEx(HKEY_CURRENT_USER, "Software", 0, KEY_SET_VALUE, &retKey);
						if (ret != ERROR_SUCCESS) {
							ge;
							SetWindowText(TxOut, "设置失败");
							RegCloseKey(retKey);
							break;
						}
						ret = RegSetValueEx(retKey, "n", 0, REG_SZ, (CONST BYTE*)c.c_str(), c.size() + 1);
						SetWindowText(TxOut, "设置成功");
						RegCloseKey(retKey);
					}
					break;
				}
				case 1016: {
					LRESULT check = SendMessage(BtTop, BM_GETCHECK, 0, 0);
					if (check == BST_CHECKED) {
						ResumeThread(thread);
					} else {
						SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
						SuspendThread(thread);
					}
					break;
				}
				case 1017: {
					LRESULT check = SendMessage(BtCur, BM_GETCHECK, 0, 0);
					if (check == BST_CHECKED) {
						ResumeThread(mouHook);
					} else {
						SuspendThread(mouHook);
						UnhookWindowsHookEx(mseHook);
					}
					break;
				}
				case 1018: {
					LRESULT check = SendMessage(BtKbh, BM_GETCHECK, 0, 0);
					if (check == BST_CHECKED) {
						ResumeThread(keyHook);
						//打开符号链接
						HANDLE hDevice = CreateFile("\\\\.\\TDKeybd", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
						if (GetLastError()) {
							PrtError(GetLastError() == ERROR_FILE_NOT_FOUND ? "解驱动键盘锁：驱动未安装" : "解驱动键盘锁：设置失败", GetLastError());
							break;
						}
						BOOL bEnable = TRUE;
						//发送控制代码
						if (DeviceIoControl(hDevice, 0x220000, &bEnable, 4, NULL, 0, NULL, NULL))
							Print("解驱动键盘锁：设置成功");
						else
							PrtError("解驱动键盘锁：设置失败",GetLastError());
						CloseHandle(hDevice);
					} else {
						SuspendThread(keyHook);
						UnhookWindowsHookEx(kbdHook);
					}
					break;
				}
				case 1019: {
					//判断是否已在运行
					DWORD dwPID = GetProcessIDFromName("MeltdownDFC.exe");
					if(dwPID) break;
					//取缓存路径，创建文件
					char szTempPath[MAX_PATH];
					GetTempPath(MAX_PATH, szTempPath);
					HANDLE hFile = CreateFile(strcat(szTempPath, "\\MeltdownDFC.exe"), GENERIC_ALL, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, NULL);
					if(hFile != INVALID_HANDLE_VALUE){
						//获取资源信息
						HRSRC hResInfo = FindResource(NULL, MAKEINTRESOURCE(2), RT_RCDATA);
						HGLOBAL hResData = LoadResource(NULL, hResInfo);
						DWORD dwSize = SizeofResource(NULL, hResInfo);
						LPVOID pData = LockResource(hResData);
						if(pData){
							//写入文件
							if(!WriteFile(hFile, pData, dwSize + 1, NULL, NULL)){
								SetWindowText(TxOut, "写入失败");
								CloseHandle(hFile);
								break;
							}
							FlushFileBuffers(hFile);
							CloseHandle(hFile);
							//执行程序
							if(WinExec(szTempPath, SW_SHOW) < 32)
								SetWindowText(TxOut, "启动失败");
							else SetWindowText(TxOut, "启动完成");
						} else SetWindowText(TxOut, "写入失败");
					} else SetWindowText(TxOut, "启动失败");
					break;
				}
				case 1020: {
					//同上
					DWORD dwPID = GetProcessIDFromName("crdisk.exe");
					if(dwPID) break;
					char szTempPath[MAX_PATH];
					GetTempPath(MAX_PATH, szTempPath);
					HANDLE hFile = CreateFile(strcat(szTempPath, "\\crdisk.exe"), GENERIC_ALL, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, NULL);
					if(hFile != INVALID_HANDLE_VALUE){
						HRSRC hResInfo = FindResource(NULL, MAKEINTRESOURCE(3), RT_RCDATA);
						HGLOBAL hResData = LoadResource(NULL, hResInfo);
						DWORD dwSize = SizeofResource(NULL, hResInfo);
						LPVOID pData = LockResource(hResData);
						if(pData){
							if(!WriteFile(hFile, pData, dwSize + 1, NULL, NULL)){
								SetWindowText(TxOut, "写入失败");
								CloseHandle(hFile);
								break;
							}
							FlushFileBuffers(hFile);
							CloseHandle(hFile);
							if(WinExec(szTempPath, SW_SHOW) < 32)
								SetWindowText(TxOut, "启动失败");
							else SetWindowText(TxOut, "启动完成");
						} else SetWindowText(TxOut, "写入失败");
					} else SetWindowText(TxOut, "启动失败");
					break;
				}
				// ===== 新增代码开始 =====
				// 处理DLL注入功能 (ID从2000开始)
				case 2000: ToggleDllFeature(0); break;
				case 2001: ToggleDllFeature(1); break;
				case 2002: ToggleDllFeature(2); break;
				case 2003: ToggleDllFeature(3); break;
				case 2004: ToggleDllFeature(4); break;
				case 2005: ToggleDllFeature(5); break;				case 2006: { // 自动关闭黑屏窗口
					LRESULT check = SendMessage(GetDlgItem(hwnd, 2006), BM_GETCHECK, 0, 0);
					g_bAutoCloseBlackScreen = (check == BST_CHECKED);
					
					if (g_bAutoCloseBlackScreen) {
						// 启用定时器（每1秒检测一次）
						g_uBlackScreenTimer = SetTimer(hwnd, 4, 1000, NULL);
						SetWindowText(TxOut, "已启用自动关闭黑屏窗口");
						Println("已启用自动关闭黑屏窗口");
					} else {
						// 关闭定时器
						if (g_uBlackScreenTimer != 0) {
							KillTimer(hwnd, g_uBlackScreenTimer);
							g_uBlackScreenTimer = 0;
						}
						SetWindowText(TxOut, "已停止自动关闭黑屏窗口");
						Println("已停止自动关闭黑屏窗口");
					}
					break;
				}
				// ===== 新增代码结束 =====
			}
			return 0;
		}
	case WM_TIMER:
		switch (wParam) {
		case 1:
			if (!asking && ask) {
				//检测鼠标左上角事件
				GetCursorPos(&p);
				if (p.x == 0 && p.y == 0) {
					asking = true;
					HWND topHwnd = GetForegroundWindow();
					if (MessageBox(hwnd, "检测到了鼠标位置变化！是否最小化焦点窗口？", "实时监测", MB_YESNO | MB_ICONINFORMATION | MB_SETFOREGROUND | MB_TOPMOST) == IDYES) {
						if(!IsHungAppWindow(topHwnd))//同上
							ShowWindow(topHwnd, SW_MINIMIZE);
					}
					asking = false;
				} else if (p.x == w && p.y == 0) {
					asking = true;
					HWND topHwnd = GetForegroundWindow();
					HHOOK hCBTHook = SetWindowsHookEx(WH_CBT, CBTProc, NULL, GetCurrentThreadId());
					int id = MessageBox(hwnd, "检测到了鼠标位置变化！是否关闭焦点窗口？", "实时监测", MB_YESNOCANCEL | MB_ICONINFORMATION | MB_SETFOREGROUND | MB_TOPMOST);
					UnhookWindowsHookEx(hCBTHook);
					if (id == IDYES) {
						PostMessage(topHwnd, WM_CLOSE, 0, 0); //异步
					} else if (id == IDNO) {
						//创建一个透明零大小的父窗口
						HWND hParent = CreateWindowEx(0, WC_STATIC, "", 0, 0, 0, 0, 0, NULL, NULL, NULL, NULL);
						//将目标窗口设为子窗口
						SetParent(topHwnd, hParent);
						ge;
						//关闭父窗口，子窗口也将一并销毁
						PostMessage(hParent, WM_CLOSE, 0, 0);
					}
					asking = false;
				}
				break;
			}
			case 2: {
				SetWindowText(hwnd, RandomWindowTitle());
				DWORD id = GetProcessIDFromName(MythwareFilename);
				if (id == 0) {
					SendMessage(TxOut, SB_SETTEXT, 1, LPARAM("极域未运行"));
					mwSts = 2;
					SetWindowText(BtKmw, "启动极域");
				} else {
					//判断广播状态，顺便判断极域是否无响应
					MW_INFO info = {}; info.pid = id;
					BOOL bWindowing = FALSE;
					EnumWindows(EnumWindowsProc, LPARAM(&info));
					hBdCst = info.hwndOfBoardcast;
					if (hBdCst) {
						LONG lStyle = GetWindowLong(hBdCst, GWL_STYLE);
						if (lStyle & WS_SYSMENU)bWindowing = TRUE;
					}
					EnableWindow(GetDlgItem(hwnd, 1014), hBdCst ? TRUE : FALSE);
					SetDlgItemText(hwnd, 1014, bWindowing ? "广播全屏化" : "广播窗口化");
					//极域状态
					mwSts = GetProcessState(id);
					std::string show;
					if (mwSts == -1)show = "极域状态未知";
					else if (mwSts == 0 && !info.bNotResponding)show = "极域运行中";
					else if (mwSts == 0 && info.bNotResponding)show = "极域无响应";
					else if (mwSts == 1)show = "极域已挂起";
					sprintf(show.data(), "%s[PID:%d]", show.c_str(), int(id));
					SendMessage(TxOut, SB_SETTEXT, 1, LPARAM(show.c_str()));
					SetWindowText(BtKmw, "杀掉极域");
				}
				RefreshDllStates();
				break;
			}
			case 3: {
				closingProcess = false;
				KillTimer(hwnd, 3);//立刻解除
			}
			case 4: { // 黑屏窗口检测定时器
				if (g_bAutoCloseBlackScreen) {
					HWND hBlackScreen = FindWindow(NULL, "Blackscreen Window");
					if (hBlackScreen != NULL) {
						SendMessage(hBlackScreen, WM_CLOSE, 0, 0);
						Sleep(100); // 等待窗口处理关闭消息
						
						if (FindWindow(NULL, "Blackscreen Window") == NULL) {
							SetWindowText(TxOut, "已关闭黑屏窗口");
							Println("检测到黑屏窗口并关闭");
						} else {
							SetWindowText(TxOut, "黑屏窗口未响应关闭请求");
							Println("黑屏窗口未响应关闭请求");
						}
					}
				}
				break;
			}
		}
		break;
	case WM_DESTROY:
		CloseHandle(thread);
		CloseHandle(keyHook);
		CloseHandle(mouHook);
		Shell_NotifyIcon(NIM_DELETE, &icon); //删除托盘图标，否则只有鼠标划过图标才消失
		UnhookWindowsHookEx(mseHook);
		UnhookWindowsHookEx(kbdHook);
		// 清理黑屏检测定时器
		if (g_uBlackScreenTimer != 0) {
			KillTimer(hwnd, g_uBlackScreenTimer);
			g_uBlackScreenTimer = 0;
		}
		//清理置顶线程
		if (hTaskManagerThread) {
			TerminateThread(hTaskManagerThread, 0);
			CloseHandle(hTaskManagerThread);
		}
		if (hBrowserThread) {
			TerminateThread(hBrowserThread, 0);
			CloseHandle(hBrowserThread);
		}
		PostQuitMessage(0);
		break;
		case WM_ACTIVATE: { // TODO: 目前可观测到的崩溃问题来自此处，可能存在内存访问隐患，需要排查
			if (LOWORD(wParam) == WA_INACTIVE) {
				if (GetWindowLong(hwnd, GWL_STYLE) & WS_VISIBLE) {
					focus = GetFocus();
					char c[10] = {};
					if (GetClassName(focus, c, 7) && _stricmp(c, "Button") == 0) {
						LONG style = GetWindowLong(focus, GWL_STYLE);
						if ((style & BS_AUTOCHECKBOX) != BS_AUTOCHECKBOX)
							SendMessage(focus, BM_SETSTYLE, 0, TRUE);
					}
				}
			} else {
				SetFocus(focus);
				char c[10] = {};
				if (GetClassName(focus, c, 7) && _stricmp(c, "Button") == 0) {
					LONG style = GetWindowLong(focus, GWL_STYLE);
					if ((style & BS_AUTOCHECKBOX) != BS_AUTOCHECKBOX)
						SendMessage(focus, BM_SETSTYLE, BS_DEFPUSHBUTTON, TRUE);
				}
			}
			return FALSE;
		}
	case WM_USER + 3:
		if (lParam == WM_LBUTTONDBLCLK) { //左键双击
			ShowWindow(hwnd, SW_SHOWNORMAL);
			SetForegroundWindow(hwnd);
		} else if (lParam == WM_RBUTTONUP) { //右键单击
			GetCursorPos(&pt);
			SetForegroundWindow(hwnd);
			HMENU hMenu = CreatePopupMenu();//托盘菜单
			AppendMenu(hMenu, MF_STRING, 1, "关闭程序");
			AppendMenu(hMenu, MF_STRING, 2, "打开界面");
			int i = TrackPopupMenu(hMenu, TPM_RETURNCMD, pt.x, pt.y, 0, hwnd, NULL);
			switch (i) {
			case 1:
				//TODO
				PostMessage(hwnd, WM_CLOSE, 0, 0);
				break;
			case 2:
				ShowWindow(hwnd, SW_SHOWNORMAL);
				SetForegroundWindow(hwnd);
				break;
			}
		}
		return FALSE;
	case WM_NOTIFY:
		switch (((LPNMHDR)lParam)->code) {
			case BCN_DROPDOWN: {
			NMBCDROPDOWN* pDropDown = (NMBCDROPDOWN*)lParam;
			if (pDropDown->hdr.hwndFrom == BtKmw) {
				// Get screen coordinates of the button.
				POINT pt;
				pt.x = pDropDown->rcButton.left;
				pt.y = pDropDown->rcButton.bottom;
				ClientToScreen(pDropDown->hdr.hwndFrom, &pt);
				// Create a menu and add items.
				HMENU hSplitMenu = CreatePopupMenu();
				LPCSTR show;
				if (mwSts != 1)show = "挂起极域";
				else if (mwSts == 1)show = "恢复极域";
				AppendMenu(hSplitMenu, MF_BYPOSITION, 1, show);
				EnableMenuItem(hSplitMenu, 1, mwSts != 2 ? MF_ENABLED : MF_GRAYED);
				// Display the menu.
				SuspendThread(thread);
				int i = TrackPopupMenu(hSplitMenu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD, pt.x, pt.y, 0, hwnd, NULL);
				ResumeThread(thread);
				switch (i) {
					case 1: {
					BOOL sts = SuspendProcess(GetProcessIDFromName(MythwareFilename), !mwSts);
					if (sts)SetWindowText(TxOut, "挂起/恢复成功");
					else SetWindowText(TxOut, "挂起/恢复失败");
					SendMessage(hwnd, WM_TIMER, WPARAM(2), 0);
					break;
				}
				}
				return TRUE;
			}
			break;
		}
		case NM_CLICK:
			if (((LPNMHDR)lParam)->hwndFrom == TxOut) {
				focus = GetFocus();
				char c[7];
				GetClassName(focus, c, 7);
				if (_stricmp(c, "Button") == 0) {
					LONG style = GetWindowLong(focus, GWL_STYLE);
					if ((style & BS_AUTOCHECKBOX) != BS_AUTOCHECKBOX)
						SendMessage(focus, BM_SETSTYLE, BS_DEFPUSHBUTTON, TRUE);
				}
				break;//避免点击输出栏发生异常
			}
			case NM_RETURN: {
				PNMLINK pNMLink = (PNMLINK)lParam;
				LITEM   item    = pNMLink->item;
				if ((((LPNMHDR)lParam)->hwndFrom == TxLnk) && (item.iLink == 0))
					ShellExecuteW(NULL, L"open", item.szUrl, NULL, NULL, SW_SHOW);
				break;
			}
		}
		break;
	case WM_LBUTTONDOWN:
		//实现空白处随意拖动
		SendMessage(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
		break;
	case WM_SYSCOMMAND:
		switch (wParam) {
			case 2: {
			if (error == -1)error = GetLastError();
			LPSTR szError = NULL;
			FormatMessage(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_IGNORE_INSERTS | FORMAT_MESSAGE_FROM_SYSTEM,
						  NULL, error, 0, (PTSTR)&szError, 0, NULL);
			char s[BUFSIZ] = {};
			sprintf(s, "GetLastError上一个错误：\n%u：%s", error, szError);
			LocalFree(HLOCAL(szError));
			MessageBox(hwnd, s, "上一个错误", MB_OK | MB_ICONINFORMATION);
			error = -1;
			break;
		}
			case 3: { // 启动任务管理器
				// 判断有没有启动
				HWND h = FindWindow("TaskManagerWindow", NULL);
				BYTE nCount = 0;
				if (!h) {
					// 如果还没有就先启动
					DWORD value = 0; HKEY retKey;
					RegOpenKeyEx(HKEY_CURRENT_USER, "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System", 
								 0, KEY_SET_VALUE | KEY_WOW64_32KEY, &retKey);
					RegSetValueEx(retKey, "DisableTaskMgr", 0, REG_DWORD, (CONST BYTE*)&value, sizeof(DWORD));
					RegFlushKey(retKey);
					RegCloseKey(retKey);
					WinExec("taskmgr", SW_SHOW);
					ge;
					do {
						// 最多等待3秒，否则停止搜寻，防止无响应（5秒）
						if (++nCount == 60) {
							SetWindowText(TxOut, "启动失败");
							return FALSE;
						}
						// 等待窗口创建完成
						Sleep(50);
						h = FindWindow("TaskManagerWindow", NULL);
					} while (!h);
				}
				
				// 获取菜单，取得勾选状态
				HMENU hm = GetMenu(h);
				MENUITEMINFO mii = {sizeof(MENUITEMINFO), MIIM_STATE};
				GetMenuItemInfo(hm, 0x7704, FALSE, &mii);
				
				// 如果未勾选就模拟勾选
				if (!(mii.fState & MFS_CHECKED))
					PostMessage(h, WM_COMMAND, 0x7704, 0);
				
				// 切换topmost状态
				g_bTaskManagerTopmost = !g_bTaskManagerTopmost;
				
				if (g_bTaskManagerTopmost) {
					if (hTaskManagerThread == NULL) {
						hTaskManagerThread = CreateThread(NULL, 0, SetTaskManagerTopmostThread, NULL, 0, NULL);
					}
					SetWindowText(TxOut, "任务管理器已置顶");
				} else {
					if (hTaskManagerThread) {
						TerminateThread(hTaskManagerThread, 0);
						CloseHandle(hTaskManagerThread);
						hTaskManagerThread = NULL;
					}
					SetWindowPos(h, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
					SetWindowText(TxOut, "任务管理器取消置顶");
				}
				break;
			}
			case 5: { // 启动默认浏览器
				// 切换topmost状态
				g_bBrowserTopmost = !g_bBrowserTopmost;
				
				if (g_bBrowserTopmost) {
					// 启动默认浏览器
					ShellExecute(NULL, "open", "http://chat.deepseek.com", NULL, NULL, SW_SHOW);
					
					if (hBrowserThread == NULL) {
						hBrowserThread = CreateThread(NULL, 0, SetBrowserTopmostThread, NULL, 0, NULL);
					}
					SetWindowText(TxOut, "浏览器已置顶");
				} else {
					if (hBrowserThread) {
						TerminateThread(hBrowserThread, 0);
						CloseHandle(hBrowserThread);
						hBrowserThread = NULL;
					}
					
					// 取消置顶时也要找到所有浏览器窗口
					DWORD pid = GetProcessIDFromName("chrome.exe");
					if (!pid) pid = GetProcessIDFromName("msedge.exe");
					if (!pid) pid = GetProcessIDFromName("firefox.exe");
					if (!pid) pid = GetProcessIDFromName("iexplore.exe");
					
					if (pid) {
						EnumWindows(CancelBrowserTopmostProc, pid); // 改为使用静态函数
					}
					SetWindowText(TxOut, "浏览器取消置顶");
				}
				break;
			}
			case 4: {
				//获取缓存目录，保存日志
				char szTempPath[MAX_PATH];
				GetTempPath(MAX_PATH, szTempPath);
				HANDLE hFile = CreateFile(strcat(szTempPath, "\\ToolkitLog.txt"), GENERIC_ALL, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, NULL);
				WriteFile(hFile, sOutPut.c_str(), sOutPut.size() + 1, NULL, NULL);
				FlushFileBuffers(hFile);
				//打开文件句柄
				ShellExecute(hwnd, "open", szTempPath, NULL, NULL, SW_SHOW);
				CloseHandle(hFile);
				break;
			}
			/*case SC_CLOSE:
			if((GetAsyncKeyState(VK_MENU) & 1)/* && (GetAsyncKeyState(VK_F4) & 1)*)break;//Alt+F4不最小化，直接关闭
			PostMessage(hwnd, WM_SYSCOMMAND, SC_MINIMIZE, lParam);//改为最小化
			return TRUE;*/
		case SC_MINIMIZE:
			SetActiveWindow(hwnd);//TODO: 检查崩溃问题
			focus = GetFocus();//防止最小化后焦点失效
		}
		return DefWindowProc(hwnd, Message, wParam, lParam);
	case WM_SIZE:
		if (wParam == SIZE_MINIMIZED) {
			ShowWindow(hwnd, SW_HIDE); //隐藏
			return TRUE;
		}
		/* All other messages (a lot of them) are processed using default procedures */
	default:
		if (Message == WM_TASKBAR)
			Shell_NotifyIcon(NIM_ADD, &icon);
		return DefWindowProc(hwnd, Message, wParam, lParam);
	}
	return TRUE;
}

// ===== DLL 注入模块实现 =====
// 说明：DLL 已作为 RCDATA 资源内嵌进程序，运行时释放到本地缓存目录再注入，
// 不再依赖外部的 dlls 目录。

static bool ExtractResourceToFile(int resId, LPCSTR szPath) {
	HRSRC hRes = FindResource(NULL, MAKEINTRESOURCE(resId), RT_RCDATA);
	if (!hRes) return false;
	DWORD dwSize = SizeofResource(NULL, hRes);
	HGLOBAL hData = LoadResource(NULL, hRes);
	if (!hData) return false;
	LPVOID pData = LockResource(hData);
	if (!pData) return false;
	// 磁盘上已有同样大小的文件就直接复用，省去每次重写
	WIN32_FILE_ATTRIBUTE_DATA fad;
	if (GetFileAttributesExA(szPath, GetFileExInfoStandard, &fad) &&
		fad.nFileSizeHigh == 0 && fad.nFileSizeLow == dwSize)
		return true;

	HANDLE hFile = CreateFileA(szPath, GENERIC_WRITE, FILE_SHARE_READ, NULL,
							   CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (hFile == INVALID_HANDLE_VALUE) return false;
	DWORD dwWritten = 0;
	BOOL bOk = WriteFile(hFile, pData, dwSize, &dwWritten, NULL);
	CloseHandle(hFile);
	return bOk && dwWritten == dwSize;
}

// 把内嵌 DLL 释放到 %LOCALAPPDATA%\MythwareToolkit\payload（取不到则用临时目录）
static bool EnsureDllFile(const DLL_ITEM& item, char* szOut, size_t cchOut) {
	char szDir[MAX_PATH] = {};
	DWORD n = GetEnvironmentVariableA("LOCALAPPDATA", szDir, MAX_PATH);
	if (n == 0 || n >= MAX_PATH) {
		if (!GetTempPathA(MAX_PATH, szDir)) return false;
	}
	size_t len = strlen(szDir);
	if (len > 0 && szDir[len - 1] == '\\') szDir[len - 1] = 0;
	strcat(szDir, "\\MythwareToolkit");
	CreateDirectoryA(szDir, NULL);
	strcat(szDir, "\\payload");
	CreateDirectoryA(szDir, NULL);
	_snprintf(szOut, cchOut, "%s\\%s", szDir, item.file);
	szOut[cchOut - 1] = 0;
	return ExtractResourceToFile(item.resId, szOut);
}

static bool IsModuleLoaded(DWORD dwPID, LPCSTR szModule) {
	HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, dwPID);
	if (hSnap == INVALID_HANDLE_VALUE) return false;
	MODULEENTRY32 me = {sizeof(me)};
	bool bFound = false;
	if (Module32First(hSnap, &me)) {
		do {
			if (_stricmp(me.szModule, szModule) == 0) { bFound = true; break; }
		} while (Module32Next(hSnap, &me));
	}
	CloseHandle(hSnap);
	return bFound;
}

static DWORD_PTR GetRemoteModuleBase(DWORD dwPID, LPCSTR szModule) {
	HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, dwPID);
	if (hSnap == INVALID_HANDLE_VALUE) return 0;
	MODULEENTRY32 me = {sizeof(me)};
	DWORD_PTR dwBase = 0;
	if (Module32First(hSnap, &me)) {
		do {
			if (_stricmp(me.szModule, szModule) == 0) { dwBase = (DWORD_PTR)me.modBaseAddr; break; }
		} while (Module32Next(hSnap, &me));
	}
	CloseHandle(hSnap);
	return dwBase;
}

// 用“本地 kernel32 内的偏移 + 目标进程 kernel32 基址”算出远端函数地址。
// 直接使用本地地址只在系统 DLL 共享同一基址时才成立，ASLR 下并不总是可靠。
static LPVOID GetRemoteProcAddress(DWORD dwPID, LPCSTR szFunc) {
	HMODULE hLocal = GetModuleHandleA("kernel32.dll");
	if (!hLocal) return NULL;
	FARPROC pLocal = GetProcAddress(hLocal, szFunc);
	if (!pLocal) return NULL;
	DWORD_PTR dwRemoteBase = GetRemoteModuleBase(dwPID, "kernel32.dll");
	if (!dwRemoteBase) return NULL;
	DWORD_PTR dwOffset = (DWORD_PTR)pLocal - (DWORD_PTR)hLocal;
	return (LPVOID)(dwRemoteBase + dwOffset);
}

typedef NTSTATUS (NTAPI *PFN_NtCreateThreadEx)(PHANDLE, ACCESS_MASK, LPVOID, HANDLE,
											  LPVOID, LPVOID, ULONG, SIZE_T, SIZE_T, SIZE_T, LPVOID);

// CreateRemoteThread 失败时改用 NtCreateThreadEx（部分受保护/钩子残留的进程会拦截前者）
static HANDLE CreateRemoteThreadCompat(HANDLE hProcess, LPVOID lpStart, LPVOID lpParam) {
	HANDLE hThread = CreateRemoteThread(hProcess, NULL, 0,
		(LPTHREAD_START_ROUTINE)lpStart, lpParam, 0, NULL);
	if (hThread) return hThread;

	HMODULE hNtdll = GetModuleHandleA("ntdll.dll");
	if (!hNtdll) return NULL;
	PFN_NtCreateThreadEx pNtCreateThreadEx =
		(PFN_NtCreateThreadEx)GetProcAddress(hNtdll, "NtCreateThreadEx");
	if (!pNtCreateThreadEx) return NULL;
	HANDLE h = NULL;
	if (pNtCreateThreadEx(&h, THREAD_ALL_ACCESS, NULL, hProcess, lpStart, lpParam,
						  0, 0, 0, 0, NULL) >= 0)
		return h;
	return NULL;
}

static bool InjectDllNow(LPCSTR szDllPath, DWORD dwPID, char* szErr, size_t cchErr) {
	szErr[0] = 0;
	const char* pName = strrchr(szDllPath, '\\');
	pName = pName ? pName + 1 : szDllPath;

	// 已经加载过就不用再注入（LoadLibrary 只会增加引用计数）
	if (IsModuleLoaded(dwPID, pName)) return true;

	EnableDebugPrivilege();

	HANDLE hProcess = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
								  PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ,
								  FALSE, dwPID);
	if (!hProcess) {
		_snprintf(szErr, cchErr, "（打开进程失败，错误码 %lu，请以管理员/System 权限运行）", GetLastError());
		return false;
	}

	// 位数校验：32 位注入器无法向 64 位进程注入 32 位 DLL
	SYSTEM_INFO si;
	GetNativeSystemInfo(&si);
	if (si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64) {
		BOOL bWow64 = FALSE;
		if (IsWow64Process(hProcess, &bWow64) && !bWow64) {
			strcpy(szErr, "（目标是 64 位进程，无法注入 32 位 DLL）");
			CloseHandle(hProcess);
			return false;
		}
	}

	SIZE_T cbPath = strlen(szDllPath) + 1;
	LPVOID pRemote = VirtualAllocEx(hProcess, NULL, cbPath, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (!pRemote) {
		_snprintf(szErr, cchErr, "（VirtualAllocEx 失败，错误码 %lu）", GetLastError());
		CloseHandle(hProcess);
		return false;
	}
	if (!WriteProcessMemory(hProcess, pRemote, szDllPath, cbPath, NULL)) {
		_snprintf(szErr, cchErr, "（WriteProcessMemory 失败，错误码 %lu）", GetLastError());
		VirtualFreeEx(hProcess, pRemote, 0, MEM_RELEASE);
		CloseHandle(hProcess);
		return false;
	}

	LPVOID pLoadLibrary = GetRemoteProcAddress(dwPID, "LoadLibraryA");
	if (!pLoadLibrary) {
		strcpy(szErr, "（定位远端 LoadLibraryA 失败）");
		VirtualFreeEx(hProcess, pRemote, 0, MEM_RELEASE);
		CloseHandle(hProcess);
		return false;
	}

	bool bOk = false;
	HANDLE hThread = CreateRemoteThreadCompat(hProcess, pLoadLibrary, pRemote);
	if (hThread) {
		DWORD dwWait = WaitForSingleObject(hThread, 10000);
		if (dwWait == WAIT_OBJECT_0) {
			DWORD dwExit = 0;
			GetExitCodeThread(hThread, &dwExit);   // LoadLibrary 返回模块句柄
			bOk = (dwExit != 0);
		}
		CloseHandle(hThread);
	}
	// 线程超时或返回值异常时以模块表为准，避免误判
	if (!bOk) bOk = IsModuleLoaded(dwPID, pName);
	if (!bOk && szErr[0] == 0)
		strcpy(szErr, "（LoadLibrary 未返回模块句柄，目标进程可能拒绝加载）");

	VirtualFreeEx(hProcess, pRemote, 0, MEM_RELEASE);
	CloseHandle(hProcess);
	return bOk;
}

static bool UnloadDllNow(DWORD dwPID, LPCSTR szModule, char* szErr, size_t cchErr) {
	szErr[0] = 0;
	if (!IsModuleLoaded(dwPID, szModule)) return true;   // 本来就没加载

	HANDLE hProcess = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
								  PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ,
								  FALSE, dwPID);
	if (!hProcess) {
		_snprintf(szErr, cchErr, "（打开进程失败，错误码 %lu）", GetLastError());
		return false;
	}

	LPVOID pFreeLibrary = GetRemoteProcAddress(dwPID, "FreeLibrary");
	bool bOk = false;
	// DLL 可能自持引用（例如内部创建了线程），FreeLibrary 一次未必能真正卸载，
	// 因此反复尝试直到模块从模块表中消失。
	for (int attempt = 0; attempt < 3 && pFreeLibrary; attempt++) {
		DWORD_PTR dwModBase = GetRemoteModuleBase(dwPID, szModule);
		if (!dwModBase) { bOk = true; break; }
		HANDLE hThread = CreateRemoteThreadCompat(hProcess, pFreeLibrary, (LPVOID)dwModBase);
		if (!hThread) break;
		if (WaitForSingleObject(hThread, 10000) == WAIT_OBJECT_0) {
			DWORD dwExit = 0;
			GetExitCodeThread(hThread, &dwExit);
		}
		CloseHandle(hThread);
		Sleep(300);
		if (!IsModuleLoaded(dwPID, szModule)) { bOk = true; break; }
	}
	if (!bOk) bOk = !IsModuleLoaded(dwPID, szModule);
	if (!bOk) strcpy(szErr, "（目标进程未释放该模块）");

	CloseHandle(hProcess);
	return bOk;
}

// 复选框回调：勾选=注入，取消=卸载
static void ToggleDllFeature(int index) {
	DLL_ITEM& item = dllList[index];
	HWND hCheck = GetDlgItem(hwnd, item.ctrlId);
	bool bWant = hCheck && SendMessage(hCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
	char szMsg[512] = {};
	char szErr[256] = {};

	DWORD dwPID = GetProcessIDFromName(MythwareFilename);
	if (dwPID == 0) {
		// 极域没运行：保留勾选状态，等它启动后由定时器自动注入
		if (bWant) SetWindowText(TxOut, "极域未运行，启动后将自动注入");
		else SetWindowText(TxOut, "极域未运行");
		return;
	}

	bool bOk;
	if (bWant) {
		char szDllPath[MAX_PATH] = {};
		if (!EnsureDllFile(item, szDllPath, MAX_PATH)) {
			bOk = false;
			strcpy(szErr, "（释放内嵌 DLL 失败）");
		} else {
			bOk = InjectDllNow(szDllPath, dwPID, szErr, sizeof(szErr));
		}
	} else {
		bOk = UnloadDllNow(dwPID, item.module, szErr, sizeof(szErr));
	}

	_snprintf(szMsg, sizeof(szMsg), "%s: %s%s%s", bWant ? "注入" : "卸载",
			  item.name, bOk ? " 成功" : " 失败", szErr);
	SetWindowText(TxOut, szMsg);
	LogLine("手动 %s pid=%lu -> %s", szMsg, dwPID, bOk ? "OK" : "FAIL");

	if (!bOk && hCheck)   // 失败时把复选框恢复到实际状态
		SendMessage(hCheck, BM_SETCHECK, bWant ? BST_UNCHECKED : BST_CHECKED, 0);

	// 广播窗口控制注入成功后，立即处理已经在播放的广播窗口
	if (bOk && bWant && strcmp(item.module, "BroadcastCtrl.dll") == 0)
		SendMessage(hwnd, WM_TIMER, 2, 0);
}

// 极域重启后自动把已勾选的功能重新注入
static void RefreshDllStates() {
	if (!hwnd) return;   // WM_CREATE 阶段全局窗口句柄还没赋值
	DWORD dwPID = GetProcessIDFromName(MythwareFilename);
	if (dwPID == 0) return;

	DWORD dwNow = GetTickCount();
	if (dwNow - g_dwLastDllRetry < 10000) return;

	// 先看有没有需要补注入的项，没有就不要占用节流窗口
	bool bAny = false;
	for (int i = 0; i < DLL_COUNT; i++) {
		HWND hCheck = GetDlgItem(hwnd, dllList[i].ctrlId);
		if (hCheck && SendMessage(hCheck, BM_GETCHECK, 0, 0) == BST_CHECKED &&
			!IsModuleLoaded(dwPID, dllList[i].module)) {
			bAny = true;
			break;
		}
	}
	if (!bAny) return;
	g_dwLastDllRetry = dwNow;

	for (int i = 0; i < DLL_COUNT; i++) {
		HWND hCheck = GetDlgItem(hwnd, dllList[i].ctrlId);
		if (!hCheck || SendMessage(hCheck, BM_GETCHECK, 0, 0) != BST_CHECKED) continue;
		if (IsModuleLoaded(dwPID, dllList[i].module)) continue;

		char szDllPath[MAX_PATH] = {};
		char szErr[256] = {};
		if (EnsureDllFile(dllList[i], szDllPath, MAX_PATH)) {
			bool bOk = InjectDllNow(szDllPath, dwPID, szErr, sizeof(szErr));
			LogLine("自动注入 %s pid=%lu -> %s %s", dllList[i].module, dwPID, bOk ? "OK" : "FAIL", szErr);
		} else {
			LogLine("自动注入 %s 释放内嵌资源失败", dllList[i].module);
		}
	}
}
/* The 'main' function of Win32 GUI programs: this is where execution starts */
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {
	//SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
	SetUnhandledExceptionFilter(GlobalExceptionHandler);
	//链接未导出API
	InitNTAPI();
	//判断是否为系统权限
	//https://www.cnblogs.com/idebug/p/11124664.html
	BOOL bIsLocalSystem = FALSE;
	PSID psidLocalSystem;
	SID_IDENTIFIER_AUTHORITY ntAuthority = SECURITY_NT_AUTHORITY;
	BOOL fSuccess = AllocateAndInitializeSid(&ntAuthority, 1, SECURITY_LOCAL_SYSTEM_RID,
											 0, 0, 0, 0, 0, 0, 0, &psidLocalSystem);
	if (fSuccess) {
		fSuccess = CheckTokenMembership(0, psidLocalSystem, &bIsLocalSystem);
		FreeSid(psidLocalSystem);
	}/*BOOL IsRunAsAdmin() {
	BOOL isAdmin = FALSE;
	PSID adminGroupSid = NULL;
	SID_IDENTIFIER_AUTHORITY ntAuthority = SECURITY_NT_AUTHORITY;
	
	if (!AllocateAndInitializeSid(&ntAuthority, 2,
	SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS,
	0, 0, 0, 0, 0, 0, &adminGroupSid)) {
	return FALSE;
	}
	
	CheckTokenMembership(NULL, adminGroupSid, &isAdmin);
	FreeSid(adminGroupSid);
	return isAdmin;
	}*/
	//以System权限启动自身
	//详见https://blog.csdn.net/weixin_42112038/article/details/126308315
	int argc; bool bStartAsSystem = false;
	LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	if (argv){
		bStartAsSystem = (!_wcsicmp(argv[1], L"-s") || !_wcsicmp(argv[1], L"/s"));
		LocalFree(argv);
	}
	if (!bIsLocalSystem && bStartAsSystem) {
		EnableDebugPrivilege();
		HANDLE hProcess = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, GetProcessIDFromName("lsass.exe"));
		if (!hProcess)hProcess = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, GetProcessIDFromName("winlogon.exe"));
		HANDLE hTokenx, hToken;
		OpenProcessToken(hProcess, TOKEN_DUPLICATE, &hTokenx);
		DuplicateTokenEx(hTokenx, MAXIMUM_ALLOWED, NULL, SecurityIdentification, TokenPrimary, &hToken);
		CloseHandle(hProcess);
		CloseHandle(hTokenx);
		STARTUPINFOW si;
		PROCESS_INFORMATION pi;
		ZeroMemory(&si, sizeof(STARTUPINFOW));
		si.cb = sizeof(STARTUPINFOW);
		GetStartupInfoW(&si);
		BOOL bResult = CreateProcessWithTokenW(hToken, LOGON_NETCREDENTIALS_ONLY, NULL, GetCommandLineW(), NORMAL_PRIORITY_CLASS, NULL, NULL, &si, &pi);
		error = GetLastError();
		CloseHandle(hToken);
		if (bResult)return 0;
		else MessageBox(NULL, "无法以系统权限运行本程序，已以普通方式运行。欲了解更多信息，请查看上一个错误。", "极域工具包", MB_ICONERROR | MB_OK);
	}
	//主程序开始
	WNDCLASSEX wc; /* A properties struct of our window */
	MSG msg; /* A temporary location for all messages */
	/* zero out the struct and set the stuff we want to modify */
	memset(&wc, 0, sizeof(wc));
	wc.cbSize		 = sizeof(WNDCLASSEX);
	wc.lpfnWndProc	 = WndProc; /* This is where we will send messages to */
	wc.hInstance	 = hInstance;
	wc.hCursor		 = LoadCursor(NULL, IDC_ARROW);
	
	/* White, COLOR_WINDOW is just a #define for a system color, try Ctrl+Clicking it */
	wc.hbrBackground = (HBRUSH)COLOR_WINDOW;
	wc.lpszClassName = "WindowClass";
	wc.hIcon		 = LoadIcon(hInstance, "MAINICON"); /* Load a standard icon */
	wc.hIconSm		 = LoadIcon(hInstance, "MAINICON"); /* use the name "A" to use the project icon */
	
	if (!RegisterClassEx(&wc)) {
		MessageBox(NULL, "窗口类注册失败！请重启程序。", "极 域 工 具 包", MB_ICONEXCLAMATION | MB_OK);
		return 0;
	}
	
	//随机窗口名
	hwnd = CreateWindowEx(WS_EX_CLIENTEDGE, "WindowClass", RandomWindowTitle(), (WS_OVERLAPPEDWINDOW | WS_VISIBLE)^WS_MAXIMIZEBOX ^ WS_SIZEBOX, 0, 0, width, height, NULL, NULL, hInstance, NULL);
	
	if (hwnd == NULL) {
		MessageBox(NULL, "窗口创建失败！请重启程序。", "极 域 工 具 包", MB_ICONEXCLAMATION | MB_OK);
		return 0;
	}

	// 2 级反截屏：窗口在截屏/录屏中完全不可见（Win10 2004+，旧系统退化为黑块）
	{
		typedef BOOL (WINAPI *PFN_SetWDA)(HWND, DWORD);
		HMODULE u32 = GetModuleHandleA("user32.dll");
		PFN_SetWDA fn = u32 ? (PFN_SetWDA)GetProcAddress(u32, "SetWindowDisplayAffinity") : NULL;
		if (fn) fn(hwnd, 0x00000011);
	}
	
	ShowWindow(hwnd, nCmdShow);
	UpdateWindow(hwnd);
	/*
	This is the heart of our program where all input is processed and
	sent to WndProc. Note that GetMessage blocks code flow until it receives something, so
	this loop will not produce unreasonably high CPU usage
	*/
	while (GetMessage(&msg, NULL, 0, 0) > 0) { /* If no error is received... */
		if (!IsDialogMessage(hwnd, &msg)) {
			TranslateMessage(&msg); /* Translate key codes to chars if present */
			DispatchMessage(&msg); /* Send it to WndProc */
		}
	}
	return msg.wParam;
}

//----------极域----------

//https://blog.csdn.net/liu_zhou_zhou/article/details/118603143
BOOL GetMythwarePasswordFromRegedit(char *str) {
	HKEY retKey;
	BYTE retKeyVal[MAX_PATH * 2] = { 0 };
	DWORD nSize = MAX_PATH * 2;
	LONG ret = RegOpenKeyEx(HKEY_LOCAL_MACHINE, "SOFTWARE\\TopDomain\\e-Learning Class\\Student", 0, KEY_QUERY_VALUE | KEY_WOW64_32KEY, &retKey);
	if (ret != ERROR_SUCCESS) {
		return FALSE;
	}
	ret = RegQueryValueExA(retKey, "knock1", NULL, NULL, (LPBYTE)retKeyVal, &nSize);
	RegCloseKey(retKey);
	if (ret != ERROR_SUCCESS) {
		return FALSE;
	}
	for (int i = 0; i < int(nSize); i += 4) {
		retKeyVal[i + 0] = (retKeyVal[i + 0] ^ 0x50 ^ 0x45);
		retKeyVal[i + 1] = (retKeyVal[i + 1] ^ 0x43 ^ 0x4c);
		retKeyVal[i + 2] = (retKeyVal[i + 2] ^ 0x4c ^ 0x43);
		retKeyVal[i + 3] = (retKeyVal[i + 3] ^ 0x45 ^ 0x50);
	}
	int sum = 0;
	for (int i = 0; i < int(nSize); i += 1) {
		if (retKeyVal[i + 1] == 0) {
			*(str + sum) = retKeyVal[i];
			sum++;
			if (retKeyVal[i] == 0) break;
		}
	}
	return TRUE;
}

//屏幕广播标题
constexpr LPCSTR sBdCst[2] = {"屏幕广播", " 正在共享屏幕"};
BOOL CALLBACK EnumWindowsProc(HWND hwnd, LPARAM lParam) {
	MW_INFO* info = (MW_INFO*)lParam; DWORD pid;
	//过滤非极域窗口。当然这里（整个程序）的问题就是无法处理多个同名进程的情况
	GetWindowThreadProcessId(hwnd, &pid);
	if(pid != info->pid)return TRUE;
	//判断是否无响应（任务管理器貌似也是这么判断的）
	HWND hOwner = GetWindow(hwnd, GW_OWNER);
	LONG l = GetWindowLong(hwnd, GWL_EXSTYLE);
	if((!hOwner || !IsWindowVisible(hOwner) || (l & WS_EX_APPWINDOW))
	   /*&& IsWindowVisible(hwnd)*/ && (l & WS_EX_TOOLWINDOW) == 0 && IsHungAppWindow(hwnd))
		info->bNotResponding = true;
	//是否是afx类名（极域使用了MFC框架），这样减少很多比较，提高效率的同时又能减少误杀
	char szClass[5];
	if (GetClassName(hwnd, szClass, 5) && _stricmp(szClass, "Afx:") == 0) {
		//获取窗口标题
		int nLength = GetWindowTextLength(hwnd);
		char szName[nLength + 2];
		GetWindowText(hwnd, szName, nLength + 1);
		//比较标题，分别是全文比较和比较末尾
		if (_stricmp(szName, sBdCst[0]) == 0 ||
			_stricmp(szName + nLength - strlen(sBdCst[1]), sBdCst[1]) == 0) {
			//将目标窗口句柄通过lParam传回调用处
			info->hwndOfBoardcast = hwnd;
			return FALSE;
		}
	}
	return TRUE;
}
/* 任务管理器判断窗口是否无响应时，调用了两个未公开函数。应该不影响我们判断，无需调用，记录在此：
User32.dll
HWND WINAPI GhostWindowFromHungWindow(HWND hwndHung);
HWND WINAPI HungWindowFromGhostWindow(HWND hwndGhost);
*/

//一招打断全部底层hook
LRESULT CALLBACK HookProc(int nCode, WPARAM wParam, LPARAM lParam) {
	return FALSE;
}

//----------界面----------

//https://www.52pojie.cn/thread-542884-1-1.html 有删改 TODO: 尝试FreeModule(libTDMaster.dll)
DWORD WINAPI KeyHookThreadProc(LPVOID lpParameter) {
	HMODULE hModule = GetModuleHandle(NULL);
	while (true) {
		kbdHook = (HHOOK)SetWindowsHookEx(WH_KEYBOARD_LL, (HOOKPROC)HookProc, hModule, 0);
		Sleep(25);
		UnhookWindowsHookEx(kbdHook);
	}
	return 0;
}
DWORD WINAPI MouseHookThreadProc(LPVOID lpParameter) {
	HMODULE hModule = GetModuleHandle(NULL);
	while (true) {
		mseHook = (HHOOK)SetWindowsHookEx(WH_MOUSE_LL, (HOOKPROC)HookProc, hModule, 0);
		ClipCursor(NULL);
		Sleep(25);
		UnhookWindowsHookEx(mseHook);
	}
	return 0;
}

DWORD WINAPI ThreadProc(LPVOID lpParameter) {
	while (true) {
		SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
		Sleep(40);//无需过快置顶，这个东西特别耗CPU
	}
	return 0L;
}

LRESULT CALLBACK CBTProc(int nCode, WPARAM wParam, LPARAM lParam) {
	if (nCode == HCBT_ACTIVATE) {
		HWND msgHwnd = HWND(wParam);
		char szClass[7];
		GetClassName(msgHwnd, szClass, 7);
		if (_stricmp("#32770", szClass) == 0) { //判断传入窗口是否是MessageBox的窗口
			//获取窗口标题
			int nLength = GetWindowTextLength(msgHwnd);
			char szName[nLength + 2];
			GetWindowText(msgHwnd, szName, nLength + 1);
			if (_stricmp(szName, "实时监测") == 0) {
				SetDlgItemText(msgHwnd, IDYES, "关闭");
				SetDlgItemText(msgHwnd, IDNO, "强制关闭");
				SetDlgItemText(msgHwnd, IDCANCEL, "取消");
				HMENU msgMenu = GetSystemMenu(msgHwnd, FALSE);
				EnableMenuItem(msgMenu, SC_CLOSE, MF_GRAYED);
			} else if (_stricmp(szName, "USB Setting") == 0) {
				SetDlgItemText(msgHwnd, IDYES, "软解禁");
				SetDlgItemText(msgHwnd, IDNO, "硬解禁");
			} else if (_stricmp(szName, "程序出现异常") == 0) {
				SetDlgItemText(msgHwnd, IDYES, "终止程序");
				SetDlgItemText(msgHwnd, IDNO, "继续");
			}
			
		}
	}
	return CallNextHookEx(NULL, nCode, wParam, lParam);
}

BOOL CALLBACK SetWindowFont(HWND hwndChild, LPARAM lParam) {
	SendMessage(hwndChild, WM_SETFONT, WPARAM(lParam), 0);
	return TRUE;
}

inline LPCSTR RandomWindowTitle() {
	//随机窗口名
	std::srand((unsigned) time(NULL));
	LPSTR title = new char[11];
	memset(title, 0, 11);
	for (int i = 0; i < 10; i++) {
		int u = std::rand(), c = u % 31;//求余31是为了减少数字出现概率
		if (c < 5)title[i] = u % 10 + '0';
		else if (c < 18)title[i] = u % 26 + 'a';
		else title[i] = u % 26 + 'A';
	}
	return title;
}

bool SetupTrayIcon(HWND m_hWnd, HINSTANCE hInstance) {
	icon.cbSize = sizeof(NOTIFYICONDATA); // 结构大小
	icon.hWnd = m_hWnd; // 接收 托盘通知消息 的窗口句柄
	icon.uID = 0;
	icon.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP; //表示uCallbackMessage 有效
	icon.uCallbackMessage = WM_USER + 3; // 消息被发送到此窗口过程
	icon.hIcon = LoadIcon(hInstance, "MAINICON");
	strcpy(icon.szTip, "极域工具包");             // 提示文本
	return 0 != Shell_NotifyIcon(NIM_ADD, &icon);
}

//----------进程----------

//https://blog.csdn.net/yanglx2022/article/details/46582629
DWORD GetProcessIDFromName(LPCSTR szName) {
	DWORD id = 0;       // 进程ID
	PROCESSENTRY32 pe;  // 进程信息
	pe.dwSize = sizeof(PROCESSENTRY32);
	HANDLE hSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); // 获取系统进程列表
	if (Process32First(hSnapshot, &pe)) {   // 返回系统中第一个进程的信息
		do {
			if (0 == _stricmp(pe.szExeFile, szName)) { // 不区分大小写比较
				id = pe.th32ProcessID;
				break;
			}
		} while (Process32Next(hSnapshot, &pe));     // 下一个进程
	}
	CloseHandle(hSnapshot);     // 删除快照
	return id;
}

//https://blog.csdn.net/zuishikonghuan/article/details/47746451
BOOL EnableDebugPrivilege() {
	HANDLE hToken;
	LUID Luid;
	TOKEN_PRIVILEGES tp;
	
	if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hToken))return FALSE;
	
	if (!LookupPrivilegeValue(NULL, SE_DEBUG_NAME, &Luid)) {
		CloseHandle(hToken);
		return FALSE;
	}
	
	tp.PrivilegeCount = 1;
	tp.Privileges[0].Luid = Luid;
	tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
	
	if (!AdjustTokenPrivileges(hToken, false, &tp, sizeof(tp), NULL, NULL)) {
		CloseHandle(hToken);
		return FALSE;
	}
	CloseHandle(hToken);
	return TRUE;
}

//用杀掉每个线程的方法解决某些进程hook住了TerminateProcess()的问题
bool KillProcess(DWORD dwProcessID, int way) {
	if (way == KILL_FORCE) {
		HANDLE hSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, dwProcessID);
		if (hSnapshot != INVALID_HANDLE_VALUE) {
			bool rtn = true;
			THREADENTRY32 te = {sizeof(te)};
			BOOL fOk = Thread32First(hSnapshot, &te);
			for (; fOk; fOk = Thread32Next(hSnapshot, &te)) {
				if (te.th32OwnerProcessID == dwProcessID) {
					HANDLE hThread = OpenThread(THREAD_TERMINATE, FALSE, te.th32ThreadID);
					if (!TerminateThread(hThread, 0)) rtn = false;
					CloseHandle(hThread);
				}
			}
			CloseHandle(hSnapshot);
			return rtn;
		}
		return false;
	} else if (way == KILL_DEFAULT) {
		//默认方法，稳定安全
		HANDLE handle = OpenProcess(PROCESS_TERMINATE, FALSE, dwProcessID);
		WINBOOL sta = TerminateProcess(handle, 0);
		CloseHandle(handle);
		return sta;
	}
	return false;
}

//挂起进程，调用未公开函数NtSuspendProcess。suspend参数决定挂起/恢复
NTSTATUS (NTAPI *NtSuspendProcess)(IN HANDLE Process);
NTSTATUS (NTAPI *NtResumeProcess)(IN HANDLE Process);

BOOL SuspendProcess(DWORD dwProcessID, BOOL suspend) {
	HANDLE handle = OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, dwProcessID);
	if (suspend) {
		return NtSuspendProcess(handle) == 0;
	} else {
		return NtResumeProcess(handle) == 0;
	}
}

//在原结构之后加上不影响结构大小的线程数组，巧妙运用越界带来的跨结构访问后面的线程结构
typedef struct _MYSYSTEM_PROCESS_INFORMATION : SYSTEM_PROCESS_INFORMATION {
	//以上为原结构内容
	SYSTEM_THREAD_INFORMATION Threads[0];
} MYSYSTEM_PROCESS_INFORMATION, *PMYSYSTEM_PROCESS_INFORMATION;

//覆盖原定义
#define SYSTEM_PROCESS_INFORMATION MYSYSTEM_PROCESS_INFORMATION
#define PSYSTEM_PROCESS_INFORMATION PMYSYSTEM_PROCESS_INFORMATION

//定义函数原型
NTSTATUS (NTAPI *MyNtQuerySystemInformation)
(IN SYSTEM_INFORMATION_CLASS SystemInformationClass, IN OUT PVOID SystemInformation,
 IN ULONG SystemInformationLength, OUT PULONG ReturnLength OPTIONAL);
#define NtQuerySystemInformation MyNtQuerySystemInformation
DWORD (NTAPI *RtlNtStatusToDosErrorNoTeb)(NTSTATUS Status);

//获取进程的状态
//返回-1，表示发生异常
//返回0，表示进程没有被挂起
//返回1，表示进程处于挂起状态
int GetProcessState(DWORD dwProcessID) {
	int nStatus = -1;
	//先调用一次，获取所需缓冲区大小
	DWORD dwSize;
	NtQuerySystemInformation(SystemProcessInformation, NULL, 0, &dwSize);
	//申请缓冲区
	HGLOBAL hBuffer = GlobalAlloc(LPTR, dwSize);
	if (hBuffer == NULL)
		return nStatus;
	PSYSTEM_PROCESS_INFORMATION pInfo = PSYSTEM_PROCESS_INFORMATION(hBuffer);
	//查询
	NTSTATUS lStatus = NtQuerySystemInformation(SystemProcessInformation, pInfo, dwSize, 0);
	if (!NT_SUCCESS(lStatus)) {
		GlobalFree(hBuffer);
		//NTSTATUS 转 win32 error
		error = RtlNtStatusToDosErrorNoTeb(lStatus);
		return nStatus;
	}
	//遍历进程
	while (true) {
		//判断是否是目标进程
		if (((DWORD)(ULONG_PTR) pInfo->UniqueProcessId) == dwProcessID) {
			nStatus = 1;
			//遍历线程
			for (ULONG i = 0; i < pInfo->NumberOfThreads; i++) {
				//如果不是在挂起，就表明程序存活，可以返回（堵塞、无响应不算挂起）
				if (pInfo->Threads[i].WaitReason != Suspended) {
					nStatus = 0;
					break;
				}
			}
			break;
		}
		//遍历进程完成
		if (pInfo->NextEntryOffset == 0)
			break;
		//移动到下一个进程信息结构的地址
		pInfo = PSYSTEM_PROCESS_INFORMATION(PBYTE(pInfo) + pInfo->NextEntryOffset);
	}
	//释放缓冲区
	GlobalFree(hBuffer);
	return nStatus;
}

//取函数地址
void InitNTAPI(){
	HMODULE ntdll = GetModuleHandle("ntdll.dll");
	Set(NtSuspendProcess, GetProcAddress(ntdll, "NtSuspendProcess"));
	Set(NtResumeProcess, GetProcAddress(ntdll, "NtResumeProcess"));
	Set(NtQuerySystemInformation, GetProcAddress(ntdll, "NtQuerySystemInformation"));
	Set(RtlNtStatusToDosErrorNoTeb, GetProcAddress(ntdll, "RtlNtStatusToDosErrorNoTeb"));
}

//----------调试----------

// 定义全局异常处理函数
LONG WINAPI GlobalExceptionHandler(EXCEPTION_POINTERS* exceptionInfo)
{
	// 弹出对话框并显示异常内容
	char message[BUFSIZ * 2] = {};
	sprintf(message, "异常代码：0x%08X；位于内存地址：0x%X\n程序将%s，如此问题依旧存在，请联系开发者", exceptionInfo->ExceptionRecord->ExceptionCode, 
			exceptionInfo->ExceptionRecord->ExceptionAddress,
			((exceptionInfo -> ExceptionRecord -> ExceptionFlags) & EXCEPTION_NONCONTINUABLE) ? "退出" : "尝试继续执行");
	HHOOK hCBTHook = SetWindowsHookEx(WH_CBT, CBTProc, NULL, GetCurrentThreadId());
	int id = MessageBox(NULL, message, "程序出现异常", MB_ICONERROR | MB_YESNO | MB_DEFBUTTON2);
	UnhookWindowsHookEx(hCBTHook);
	if(id == IDYES){
		//LPSTR szCmd = GetCommandLine();
		//WinExec(szCmd, SW_SHOW);
		//return EXCEPTION_EXECUTE_HANDLER;
		return EXCEPTION_CONTINUE_SEARCH;
	} else if(id == IDNO){
		// 返回处理结果，继续执行程序或退出
		return ((exceptionInfo -> ExceptionRecord -> ExceptionFlags) & EXCEPTION_NONCONTINUABLE)?
		EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_EXECUTION;
	}
	return EXCEPTION_EXECUTE_HANDLER;
}

inline void PrtError(LPCSTR szDes, LRESULT lResult) {
	DWORD dwError = lResult == 0 ? GetLastError() : lResult & 0xFFFF;
	LPSTR szError = NULL;
	FormatMessage(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_IGNORE_INSERTS | FORMAT_MESSAGE_FROM_SYSTEM,
				  NULL, dwError, 0, (PTSTR)&szError, 0, NULL);
	char s[BUFSIZ] = {};
	sprintf(s, "%s：%u-%s", szDes, dwError, szError);
	LocalFree(HLOCAL(szError));
	size_t uSize = strlen(s);
	//过滤末尾换行符
	if(*(s+uSize-1) == '\n')*(WORD*)(s+uSize-2) = 0;
	Println(s);
}

inline LPSTR FormatLogTime(){
	//申请内存，获得时间
	LPVOID lpBuffer = VirtualAlloc(NULL, 64, MEM_COMMIT, PAGE_READWRITE);
	SYSTEMTIME time;
	GetLocalTime(&time);
	LPSTR szBuffer = LPSTR(lpBuffer);
	//格式化
	sprintf(szBuffer, "[%04d-%02d-%02d %02d:%02d:%02d.%03d] ", 
			time.wYear, time.wMonth, time.wDay,
			time.wHour, time.wMinute, time.wSecond, time.wMilliseconds);
	return szBuffer;
}

