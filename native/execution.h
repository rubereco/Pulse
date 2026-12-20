#pragma once
enum { STANDARD,LOW_PRIORITY,ECO,PREFER,PINNED,GAMING,MODE_COUNT };
static const WCHAR *modeNames[]={L"Standard",L"Below normal",L"Eco",L"Prefer low",L"Pinned",L"Gaming"};
static int execution;
static BOOL modeFailed;
static ULONG lowIds[64],lowCount;
static DWORD_PTR lowMask,restoreMask;
static WCHAR lowList[256];
static void findLowCpus(void){
    lowMask=lowCount=0;lowList[0]=0;
    DWORD_PTR allowed,system;
    ULONG bytes=0;
    if(GetActiveProcessorGroupCount()!=1||!GetProcessAffinityMask(GetCurrentProcess(),&allowed,&system))return;
    GetSystemCpuSetInformation(NULL,0,&bytes,GetCurrentProcess(),0);
    if(!bytes)return;
    BYTE *data=malloc(bytes);
    if(!data)return;
    int minClass=256,maxClass=-1;
    if(GetSystemCpuSetInformation((void*)data,bytes,&bytes,GetCurrentProcess(),0)){
        for(ULONG off=0;off<bytes;){
            SYSTEM_CPU_SET_INFORMATION *p=(void*)(data+off);
            if(!p->Size||p->Size>bytes-off)break;
            off+=p->Size;
            if(p->Type!=CpuSetInformation||p->CpuSet.Group||p->CpuSet.RealTime||
                (p->CpuSet.Allocated&&!p->CpuSet.AllocatedToTargetProcess))continue;
            unsigned n=p->CpuSet.LogicalProcessorIndex;
            if(n>=8*sizeof(allowed)||!(allowed&((DWORD_PTR)1<<n)))continue;
            int rank=p->CpuSet.SchedulingClass;
            if(rank>maxClass)maxClass=rank;
            if(rank<minClass){lowMask=lowCount=0;minClass=rank;lowList[0]=0;}
            if(rank==minClass&&lowCount<COUNT(lowIds)){
                lowMask|=(DWORD_PTR)1<<n;
                WCHAR item[10];swprintf(item,10,L"%ls%u",lowCount?L", ":L"",n);
                wcscat(lowList,item);lowIds[lowCount++]=p->CpuSet.Id;
            }
        }
    }
    free(data);
    if(minClass>=maxClass){lowMask=lowCount=0;lowList[0]=0;}
}
static BOOL setEco(BOOL on){
    ULONG speed=on?THREAD_POWER_THROTTLING_EXECUTION_SPEED:0;
    THREAD_POWER_THROTTLING_STATE state={THREAD_POWER_THROTTLING_CURRENT_VERSION,speed,speed};
    return SetThreadInformation(GetCurrentThread(),ThreadPowerThrottling,&state,sizeof(state));
}
static BOOL applyMode(int next){
    HANDLE t=GetCurrentThread();
    modeFailed=TRUE;
    if(next<0||next>=MODE_COUNT||(next>=PREFER&&!lowCount))return FALSE;
    if(execution==PINNED&&!SetThreadAffinityMask(t,restoreMask))return FALSE;
    if((execution==PREFER||execution==GAMING)&&!SetThreadSelectedCpuSets(t,NULL,0))return FALSE;
    if(execution==ECO&&!setEco(FALSE))return FALSE;
    if(execution!=STANDARD&&!SetThreadPriority(t,THREAD_PRIORITY_NORMAL))return FALSE;
    execution=STANDARD;
    if((next==LOW_PRIORITY||next==GAMING||next==ECO)&&!SetThreadPriority(t,THREAD_PRIORITY_BELOW_NORMAL))return FALSE;
    if((next==ECO&&!setEco(TRUE))||
       ((next==PREFER||next==GAMING)&&!SetThreadSelectedCpuSets(t,lowIds,lowCount))||
       (next==PINNED&&!(restoreMask=SetThreadAffinityMask(t,lowMask)))){
        SetThreadPriority(t,THREAD_PRIORITY_NORMAL);return FALSE;
    }
    execution=next;modeFailed=FALSE;
    return TRUE;
}
