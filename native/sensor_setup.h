// Optional, interactive setup. Normal monitoring never loads WinHTTP or opens a connection.
#pragma once
#include <winhttp.h>
#include <wintrust.h>
#include <softpub.h>
#include <wincrypt.h>
#include <sddl.h>

#define SETUP_TITLE L"Pulse  •  Advanced CPU sensors"
#define SETUP_BYTES 3410960u
static const WCHAR setupPath[]=L"/namazso/PawnIO.Setup/releases/download/2.2.0/PawnIO_setup.exe";

static BOOL verifySetup(HANDLE file,const WCHAR *path){
    static const BYTE expected[32]={
        0x1f,0x51,0x9a,0x22,0xe4,0x71,0x87,0xf7,0x0a,0x13,0x79,0xa4,0x8c,0xa6,0x04,0x98,
        0x1c,0x4f,0xcf,0x69,0x4f,0x4e,0x65,0xb7,0x34,0xaa,0xa7,0x4a,0x9f,0xba,0x30,0x32};
    HCRYPTPROV provider=0;HCRYPTHASH hash=0;
    BYTE buf[32768],digest[32];DWORD size=sizeof(digest),n;
    LARGE_INTEGER bytes;
    BOOL valid=GetFileSizeEx(file,&bytes)&&bytes.QuadPart==SETUP_BYTES&&
        SetFilePointerEx(file,(LARGE_INTEGER){0},NULL,FILE_BEGIN)&&
        CryptAcquireContextW(&provider,NULL,NULL,PROV_RSA_AES,CRYPT_VERIFYCONTEXT)&&
        CryptCreateHash(provider,CALG_SHA_256,0,0,&hash);
    while(valid){
        valid=ReadFile(file,buf,sizeof(buf),&n,NULL);
        if(!valid||!n)break;
        valid=CryptHashData(hash,buf,n,0);
    }
    valid=valid&&CryptGetHashParam(hash,HP_HASHVAL,digest,&size,0)&&
        size==sizeof(expected)&&!memcmp(expected,digest,sizeof(expected));
    if(hash)CryptDestroyHash(hash);
    if(provider)CryptReleaseContext(provider,0);
    if(!valid)return FALSE;
    HMODULE trust=LoadLibraryExW(L"wintrust.dll",NULL,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!trust)return FALSE;
    LONG (WINAPI *verify)(HWND,GUID*,LPVOID)=(void*)GetProcAddress(trust,"WinVerifyTrust");
    GUID policy=WINTRUST_ACTION_GENERIC_VERIFY_V2;
    WINTRUST_FILE_INFO info={.cbStruct=sizeof(info),.pcwszFilePath=path,.hFile=file};
    WINTRUST_DATA data={.cbStruct=sizeof(data),.dwUIChoice=WTD_UI_NONE,
        .fdwRevocationChecks=WTD_REVOKE_WHOLECHAIN,.dwUnionChoice=WTD_CHOICE_FILE,.pFile=&info,
        .dwStateAction=WTD_STATEACTION_VERIFY};
    valid=verify&&verify(NULL,&policy,&data)==ERROR_SUCCESS;
    data.dwStateAction=WTD_STATEACTION_CLOSE;
    if(verify)verify(NULL,&policy,&data);
    FreeLibrary(trust);
    return valid;
}

static BOOL downloadSetup(HANDLE file){
    HMODULE dll=LoadLibraryExW(L"winhttp.dll",NULL,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!dll)return FALSE;
    BOOL ok=FALSE;
    HINTERNET session=NULL,host=NULL,request=NULL;
    #define HTTP(fn) __typeof__(&WinHttp##fn) fn=(void*)GetProcAddress(dll,"WinHttp" #fn);if(!fn)goto done
    HTTP(Open);HTTP(SetTimeouts);HTTP(Connect);HTTP(OpenRequest);HTTP(SendRequest);
    HTTP(ReceiveResponse);HTTP(QueryHeaders);HTTP(ReadData);HTTP(CloseHandle);
    #undef HTTP
    session=Open(L"Pulse sensor setup",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,NULL,NULL,0);
    if(!session||!SetTimeouts(session,10000,10000,20000,20000))goto done;
    host=Connect(session,L"github.com",INTERNET_DEFAULT_HTTPS_PORT,0);
    if(!host)goto done;
    request=OpenRequest(host,L"GET",setupPath,NULL,NULL,NULL,WINHTTP_FLAG_SECURE);
    DWORD code=0,size=sizeof(code);
    if(!request||!SendRequest(request,NULL,0,NULL,0,0,0)||!ReceiveResponse(request,NULL)||
        !QueryHeaders(request,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,NULL,&code,&size,NULL)||code!=200)goto done;
    BYTE buf[32768];DWORD total=0,n,written;
    while(ReadData(request,buf,sizeof(buf),&n)){
        if(!n){ok=total==SETUP_BYTES;break;}
        if(n>SETUP_BYTES-total||!WriteFile(file,buf,n,&written,NULL)||written!=n)break;
        total+=n;
    }
done:
    if(request)CloseHandle(request);
    if(host)CloseHandle(host);
    if(session)CloseHandle(session);
    FreeLibrary(dll);
    return ok;
}

// Only the elevated copy stages the verified installer. Never run from a shared writable folder.
static const WCHAR *installPawnIO(void){
    WCHAR root[MAX_PATH],dir[MAX_PATH],path[MAX_PATH];
    PSECURITY_DESCRIPTOR sd=NULL;
    const WCHAR *failure=L"Could not create a private setup folder in Program Files.";
    if(FAILED(SHGetFolderPathW(NULL,CSIDL_PROGRAM_FILES,NULL,0,root))||wcslen(root)>MAX_PATH-80||
        !ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:P(A;OICI;FA;;;BA)(A;OICI;FA;;;SY)",SDDL_REVISION_1,&sd,NULL))return failure;
    SECURITY_ATTRIBUTES sa={sizeof(sa),sd,FALSE};
    swprintf(dir,COUNT(dir),L"%ls\\PulseSetup-%lu-%llu",root,GetCurrentProcessId(),GetTickCount64());
    BOOL made=CreateDirectoryW(dir,&sa);
    LocalFree(sd);
    if(!made)return failure;
    swprintf(path,COUNT(path),L"%ls\\PawnIO_setup.exe",dir);
    HANDLE file=CreateFileW(path,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(file==INVALID_HANDLE_VALUE){RemoveDirectoryW(dir);return failure;}
    BOOL downloaded=downloadSetup(file);
    CloseHandle(file);
    failure=L"Could not download PawnIO 2.2.0 from GitHub. Check your connection and try again.";
    if(downloaded){
        file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
        failure=L"PawnIO failed the SHA-256 or Windows signature check. Setup was blocked.";
        if(file!=INVALID_HANDLE_VALUE&&verifySetup(file,path)){
            STARTUPINFOW si={.cb=sizeof(si)};PROCESS_INFORMATION pi={0};
            failure=L"Windows could not start the PawnIO installer.";
            if(CreateProcessW(path,NULL,NULL,NULL,FALSE,0,NULL,dir,&si,&pi)){
                CloseHandle(pi.hThread);
                DWORD code=1;
                WaitForSingleObject(pi.hProcess,INFINITE);
                GetExitCodeProcess(pi.hProcess,&code);CloseHandle(pi.hProcess);
                failure=code==ERROR_SUCCESS?NULL:code==ERROR_SUCCESS_REBOOT_REQUIRED?
                    L"Restart Windows to finish installing PawnIO, then enable advanced sensors again.":
                    L"PawnIO setup was canceled or did not finish. You can try again from Settings.";
            }
        }
        if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);
    }
    DeleteFileW(path);RemoveDirectoryW(dir);
    return failure;
}

// The normal process continues sampling until a visible replacement window exists.
static HANDLE sensorChild;
static BOOL offerSensors(void){
    return !temporary&&(sensorState==SENSOR_MISSING||sensorState==SENSOR_DENIED);
}
typedef struct {DWORD pid;BOOL ready;} SensorLaunch;
static BOOL CALLBACK findSensorWindow(HWND hwnd,LPARAM data){
    SensorLaunch *launch=(SensorLaunch*)data;
    DWORD pid=0;WCHAR cls[64];
    GetWindowThreadProcessId(hwnd,&pid);
    if(pid==launch->pid&&IsWindowVisible(hwnd)&&GetClassNameW(hwnd,cls,COUNT(cls))&&!wcscmp(cls,L"PulseMonitor")){
        launch->ready=TRUE;
        return FALSE;
    }
    return TRUE;
}
static void finishSensorLaunch(void){
    KillTimer(window,4);
    if(sensorChild){CloseHandle(sensorChild);sensorChild=NULL;}
    SetWindowTextW(buttons[SENSORS],L"Enable advanced sensors");
    EnableWindow(buttons[SENSORS],TRUE);
}
static void checkSensorLaunch(void){
    if(!sensorChild)return;
    if(WaitForSingleObject(sensorChild,0)!=WAIT_TIMEOUT){finishSensorLaunch();return;}
    SensorLaunch launch={.pid=GetProcessId(sensorChild)};
    if(!launch.pid){finishSensorLaunch();return;}
    EnumWindows(findSensorWindow,(LPARAM)&launch);
    if(launch.ready){
        finishSensorLaunch();
        DestroyWindow(window);
    }
}
static void enableSensors(void){
    if(!offerSensors()||sensorChild||!IsWindowEnabled(buttons[SENSORS]))return;
    if(bench.running){
        MessageBoxW(window,L"Finish the current benchmark before restarting Pulse.",SETUP_TITLE,MB_OK);
        return;
    }
    BOOL install=sensorState==SENSOR_MISSING;
    const WCHAR *message=install?
        L"Restart Pulse as administrator to read AMD CPU temperature and power?\n\n"
        L"Pulse will download the official PawnIO 2.2.0 installer from GitHub (3.25 MiB), verify it and open setup. "
        L"Choose the signed driver. It stays installed until you uninstall it in Windows Settings.\n\n"
        L"A successful restart clears this session’s history. Canceling keeps this window open.":
        L"Restart Pulse as administrator to read AMD CPU temperature and power through PawnIO?\n\n"
        L"A successful restart clears this session’s history. Canceling keeps this window open.";
    EnableWindow(buttons[SENSORS],FALSE);
    if(MessageBoxW(window,message,SETUP_TITLE,MB_OKCANCEL|MB_ICONINFORMATION|MB_DEFBUTTON2)!=IDOK){
        finishSensorLaunch();return;
    }
    WCHAR exe[MAX_PATH];
    DWORD len=GetModuleFileNameW(NULL,exe,COUNT(exe));
    SHELLEXECUTEINFOW launch={.cbSize=sizeof(launch),.hwnd=window,.lpVerb=L"runas",.lpFile=exe,
        .lpParameters=install?L"--install-pawnio":L"--advanced-sensors",
        .nShow=SW_SHOWNORMAL,.fMask=SEE_MASK_NOCLOSEPROCESS|SEE_MASK_NOASYNC|SEE_MASK_FLAG_NO_UI};
    SetWindowTextW(buttons[SENSORS],install?L"Setting up PawnIO…":L"Restarting Pulse…");
    if(!len||len>=COUNT(exe)||!SetTimer(window,4,300,NULL)){
        finishSensorLaunch();
        MessageBoxW(window,L"Could not prepare to restart Pulse.",SETUP_TITLE,MB_ICONERROR);return;
    }
    if(!ShellExecuteExW(&launch)||!launch.hProcess){
        DWORD error=GetLastError();
        finishSensorLaunch();
        if(error!=ERROR_CANCELLED)MessageBoxW(window,L"Windows could not restart Pulse as administrator.",SETUP_TITLE,MB_ICONERROR);
        return;
    }
    sensorChild=launch.hProcess;
}
static BOOL prepareAdvancedSensors(BOOL install){
    if(sensorState==SENSOR_READY)return TRUE;
    const WCHAR *failure=NULL;
    if(install&&sensorState==SENSOR_MISSING&&IsUserAnAdmin()){
        failure=installPawnIO();
        if(!failure)openSensor();
    }
    if(sensorState==SENSOR_READY)return TRUE;
    MessageBoxW(NULL,failure?failure:
        L"Pulse could not open the signed PawnIO module. Check that the driver is installed and running, then try again.",
        SETUP_TITLE,MB_ICONWARNING|MB_SETFOREGROUND);
    return FALSE;
}
