#pragma once
// Reuse two snapshots sorted by PID. Sorting and filtering move pointers only.
typedef struct {
    DWORD pid,threads;
    uint64_t start,time,bytes,io;
    double load,rate;
    WCHAR name[260],number[16];
} Row;
typedef struct {Row *rows;int n,capacity;} Snapshot;
static Snapshot current,spare;
static Row **shown;
static int shownCount,shownCapacity,sortCol=2,sortDir=-1;
static BYTE *snapshotData;
static ULONG snapshotSize;
static double snapshotTime;
static BOOL queryFailed;
static HWND grid,searchBox,endButton;
static const WCHAR *headers[]={L"Process",L"PID",L"CPU",L"RAM (MiB)",L"RAM %",L"I/O (MiB/s)",L"Threads"};
static int pidOrder(const void *x,const void *y){
    DWORD a=((const Row*)x)->pid,b=((const Row*)y)->pid;
    return (a>b)-(a<b);
}
static int displayOrder(const void *x,const void *y){
    Row *a=*(Row*const*)x,*b=*(Row*const*)y;
    int d;
    #define CMP(field) ((a->field>b->field)-(a->field<b->field))
    switch(sortCol){
        case 0:d=lstrcmpiW(a->name,b->name);break;
        case 1:d=CMP(pid);break;
        case 2:d=CMP(load);break;
        case 3:case 4:d=CMP(bytes);break;
        case 5:d=CMP(rate);break;
        default:d=CMP(threads);
    }
    return d?d*sortDir:CMP(pid);
    #undef CMP
}
static Row *selection(void){
    int i=ListView_GetNextItem(grid,-1,LVNI_SELECTED);
    return i<0||i>=shownCount?NULL:shown[i];
}
static void filterRows(void){
    WCHAR query[260];GetWindowTextW(searchBox,query,COUNT(query));
    Row *sel=selection();
    if(current.n>shownCapacity){
        Row **tmp=realloc(shown,(current.n+64)*sizeof(*shown));
        if(!tmp){current.n=0;queryFailed=TRUE;}
        else{shown=tmp;shownCapacity=current.n+64;}
    }
    shownCount=0;
    for(int i=0;i<current.n;i++){
        Row *r=&current.rows[i];
        if(!*query||StrStrIW(r->name,query)||wcsstr(r->number,query))shown[shownCount++]=r;
    }
    if(shownCount>1)qsort(shown,shownCount,sizeof(*shown),displayOrder);
    int target=-1;
    if(sel)for(int i=0;i<shownCount;i++)
        if(shown[i]->pid==sel->pid && shown[i]->start==sel->start){target=i;break;}
    if(sel)ListView_SetItemState(grid,-1,0,LVIS_SELECTED|LVIS_FOCUSED);
    ListView_SetItemCountEx(grid,shownCount,LVSICF_NOSCROLL|LVSICF_NOINVALIDATEALL);
    if(target>=0)ListView_SetItemState(grid,target,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
    EnableWindow(endButton,target>=0);
    InvalidateRect(grid,NULL,FALSE);
}
static void freeRows(void){
    shownCount=0;
    ListView_SetItemCount(grid,0);
    free(snapshotData);snapshotData=NULL;snapshotSize=0;
    free(current.rows);free(spare.rows);free(shown);
    current=(Snapshot){0};spare=(Snapshot){0};shown=NULL;shownCapacity=0;snapshotTime=0;
}
static BOOL readRows(double now){
    ULONG n=0;
    for(;;){
        LONG status=NtQuerySystemInformation(5,snapshotData,snapshotSize,&n);
        if(!status)break;
        if((ULONG)status!=0xc0000004u||n>64000000||snapshotSize>=64000000)return FALSE;
        ULONG cap=max(snapshotSize+65536,n+65536);
        BYTE *buf=realloc(snapshotData,cap);
        if(!buf)return FALSE;
        snapshotData=buf;snapshotSize=cap;
    }
    double elapsed=now-snapshotTime;
    spare.n=0;
    // x64 SYSTEM_PROCESS_INFORMATION, fixed-size prefix followed by thread records.
    for(ULONG off=0;off+256<=n;){
        BYTE *p=snapshotData+off;
        #define AT(type,offset) (*(type*)(p+offset))
        DWORD id=AT(DWORD,80),next=AT(DWORD,0);
        if(id){
            if(spare.n==spare.capacity){
                Row *tmp=realloc(spare.rows,(spare.capacity+128)*sizeof(Row));
                if(!tmp)return FALSE;
                spare.rows=tmp;spare.capacity+=128;
            }
            Row *r=&spare.rows[spare.n++];
            r->pid=id;r->start=AT(uint64_t,32);r->threads=AT(DWORD,4);
            r->time=AT(uint64_t,40)+AT(uint64_t,48);r->bytes=AT(uint64_t,144);
            r->io=AT(uint64_t,232)+AT(uint64_t,240);r->load=r->rate=-1;
            Row *prev=current.n?bsearch(r,current.rows,current.n,sizeof(Row),pidOrder):NULL;
            if(prev&&prev->start==r->start&&elapsed>0){
                wcscpy(r->name,prev->name);wcscpy(r->number,prev->number);
                r->load=r->time<prev->time?0:fmin(100,(r->time-prev->time)/1e5/elapsed/threadCount);
                r->rate=r->io<prev->io?0:(r->io-prev->io)/MIB/elapsed;
            }else{
                swprintf(r->number,COUNT(r->number),L"%lu",id);
                WCHAR *name=AT(WCHAR*,64);int len=min(259,AT(WORD,56)/2);
                if(len && (uintptr_t)name>=(uintptr_t)snapshotData && (uintptr_t)name<=(uintptr_t)snapshotData+n-len*2){
                    memcpy(r->name,name,len*2);r->name[len]=0;
                }else wcscpy(r->name,L"System");
            }
        }
        #undef AT
        if(next<256||next>n-off)break;
        off+=next;
    }
    if(spare.n>1)qsort(spare.rows,spare.n,sizeof(Row),pidOrder);
    Snapshot old=current;current=spare;spare=old;snapshotTime=now;
    return TRUE;
}
static void cell(NMLVDISPINFOW *info){
    LVITEMW *item=&info->item;
    if(!(item->mask&LVIF_TEXT)||item->iItem<0||item->iItem>=shownCount)return;
    Row *r=shown[item->iItem];
    WCHAR *out=item->pszText;int n=item->cchTextMax;
    if(!out||n<=0)return;
    switch(item->iSubItem){
        case 0:lstrcpynW(out,r->name,n);break;
        case 1:lstrcpynW(out,r->number,n);break;
        case 2:swprintf(out,n,r->load<0?L"—":L"%.1f%%",r->load);break;
        case 3:swprintf(out,n,L"%.1f",r->bytes/MIB);break;
        case 4:swprintf(out,n,L"%.2f%%",100.*r->bytes/GIB/ram.total);break;
        case 5:swprintf(out,n,r->rate<0?L"—":L"%.2f",r->rate);break;
        case 6:swprintf(out,n,L"%lu",r->threads);break;
    }
}
static void endTask(HWND owner){
    Row *sel=selection();if(!sel)return;
    Row r=*sel; // modal dialog can pump timer messages
    if(r.pid<=4||!r.start||r.pid==GetCurrentProcessId()){
        MessageBoxW(owner,L"This task is protected.",L"Pulse",MB_OK);return;
    }
    WCHAR msg[400];
    swprintf(msg,COUNT(msg),L"Force close %ls (PID %lu)? Unsaved work may be lost.",r.name,r.pid);
    if(MessageBoxW(owner,msg,L"End task",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES)return;
    HANDLE h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|PROCESS_TERMINATE,FALSE,r.pid);
    FILETIME start,end,k,u;BOOL critical=TRUE;
    BOOL ok=h&&GetProcessTimes(h,&start,&end,&k,&u)&&ticks(start)==r.start&&
        IsProcessCritical(h,&critical)&&!critical&&TerminateProcess(h,1);
    if(h)CloseHandle(h);
    if(!ok)MessageBoxW(owner,L"The process exited, is protected, or could not be closed.",L"Pulse",MB_OK);
}
