#pragma once
enum { CPU_LOG=1, GPU_LOG=2, RAM_LOG=4, VRAM_LOG=8, DISK_LOG=16, CORE_LOG=32, ALL_LOG=63 };
static const int periods[]={1,2,5,10,30};
static int period=5,mask=ALL_LOG;
static BOOL saveFailed,temporary;
static const WCHAR *settingsKey=L"Software\\PulseMonitor";
static BOOL validPeriod(int seconds){
    for(int i=0;i<COUNT(periods);i++)if(periods[i]==seconds)return TRUE;
    return FALSE;
}
// Only numeric preferences are persisted. No timestamps, hardware or samples.
typedef struct {DWORD refresh,period,mask,record,tray;} Preferences;
static void loadPreferences(void){
    DWORD mode=0,n=sizeof(mode);
    if(!RegGetValueW(HKEY_CURRENT_USER,settingsKey,L"ExecutionMode",RRF_RT_REG_DWORD,NULL,&mode,&n)&&mode<MODE_COUNT)
        applyMode(mode);
    Preferences p;
    DWORD size=sizeof(p);
    if(RegGetValueW(HKEY_CURRENT_USER,settingsKey,L"PreferencesV1",RRF_RT_REG_BINARY,NULL,&p,&size)
       ||size!=sizeof(p)||p.refresh<10||p.refresh>60000||!validPeriod(p.period)
       ||!p.mask||p.mask>ALL_LOG||p.record>1||p.tray>1)return;
    interval=p.refresh;period=p.period;mask=p.mask;recording=p.record;hideToTray=p.tray;
}
static void savePreferences(void){
    if(temporary)return;
    Preferences p={interval,period,mask,recording,hideToTray};
    DWORD mode=execution;
    saveFailed=RegSetKeyValueW(HKEY_CURRENT_USER,settingsKey,L"ExecutionMode",REG_DWORD,&mode,sizeof(mode))!=ERROR_SUCCESS;
    saveFailed|=RegSetKeyValueW(HKEY_CURRENT_USER,settingsKey,L"PreferencesV1",REG_BINARY,&p,sizeof(p))!=ERROR_SUCCESS;
}
static BOOL gpuRecording(void){return recording && (mask&(GPU_LOG|VRAM_LOG));}
