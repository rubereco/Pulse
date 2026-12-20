#pragma once
#include <winioctl.h>
#define DISK_LIMIT 32
typedef struct {
    WCHAR path[48],letters[84],name[128];
    int id;
    DISK_PERFORMANCE prior;
    double busy,read,write,size;
    DWORD queue;
    BOOL ready,valid;
} Drive;
static Drive drives[DISK_LIMIT];
static int diskCount;
static double totalRead,totalWrite,maxBusy,diskStamp;
static BOOL scanned;
static unsigned scanVersion;
static HANDLE openDevice(const WCHAR *path){
    return CreateFileW(path,0,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,0,NULL);
}
static void scanDrives(void){
    diskCount=0;diskStamp=0;scanned=TRUE;scanVersion++;
    memset(drives,0,sizeof(drives));
    for(int id=0;id<DISK_LIMIT;id++){
        Drive *d=drives+diskCount;
        swprintf(d->path,COUNT(d->path),L"\\\\.\\PhysicalDrive%d",id);
        HANDLE dev=openDevice(d->path);
        if(dev==INVALID_HANDLE_VALUE)continue;
        d->id=id;d->size=NAN;
        BYTE buf[2048]={0};DWORD n;
        STORAGE_PROPERTY_QUERY query={.PropertyId=StorageDeviceProperty,.QueryType=PropertyStandardQuery};
        if(DeviceIoControl(dev,IOCTL_STORAGE_QUERY_PROPERTY,&query,sizeof(query),buf,sizeof(buf)-1,&n,NULL)&&n>=sizeof(STORAGE_DEVICE_DESCRIPTOR)){
            DWORD offset=((STORAGE_DEVICE_DESCRIPTOR*)buf)->ProductIdOffset;
            if(offset&&offset<n)MultiByteToWideChar(CP_ACP,0,(char*)buf+offset,-1,d->name,COUNT(d->name));
        }
        if(DeviceIoControl(dev,IOCTL_DISK_GET_DRIVE_GEOMETRY_EX,NULL,0,buf,sizeof(buf),&n,NULL)&&n>=32)
            d->size=((DISK_GEOMETRY_EX*)buf)->DiskSize.QuadPart/GIB;
        CloseHandle(dev);diskCount++;
    }
    DWORD mask=GetLogicalDrives();
    for(int i=0;i<26;i++){
        WCHAR root[]=L"A:\\",path[]=L"\\\\.\\A:";
        root[0]=path[4]='A'+i;
        if(!(mask&(1u<<i))||GetDriveTypeW(root)!=DRIVE_FIXED)continue;
        HANDLE dev=openDevice(path);
        if(dev==INVALID_HANDLE_VALUE)continue;
        STORAGE_DEVICE_NUMBER num;DWORD n;
        if(DeviceIoControl(dev,IOCTL_STORAGE_GET_DEVICE_NUMBER,NULL,0,&num,sizeof(num),&n,NULL))
            for(int j=0;j<diskCount;j++)if((DWORD)drives[j].id==num.DeviceNumber){
                WCHAR *s=drives[j].letters+lstrlenW(drives[j].letters);
                s[0]=root[0];s[1]=':';s[2]=' ';s[3]=0;
            }
        CloseHandle(dev);
    }
}
static void sampleDrive(Drive *d){
        d->busy=d->read=d->write=NAN;
        HANDLE dev=openDevice(d->path);DISK_PERFORMANCE p;DWORD bytes;
        d->valid=dev!=INVALID_HANDLE_VALUE&&DeviceIoControl(dev,IOCTL_DISK_PERFORMANCE,NULL,0,&p,sizeof(p),&bytes,NULL)&&bytes>=sizeof(p);
        if(dev!=INVALID_HANDLE_VALUE)CloseHandle(dev);
        if(!d->valid){d->ready=FALSE;return;}
        d->queue=p.QueueDepth;
        DISK_PERFORMANCE *a=&d->prior;
        double dt=(double)(p.QueryTime.QuadPart-a->QueryTime.QuadPart);
        if(d->ready && dt>0 && p.BytesRead.QuadPart>=a->BytesRead.QuadPart && p.BytesWritten.QuadPart>=a->BytesWritten.QuadPart){
            d->busy=fmax(0,fmin(100,100*(1-(p.IdleTime.QuadPart-a->IdleTime.QuadPart)/dt)));
            d->read=(p.BytesRead.QuadPart-a->BytesRead.QuadPart)*1e7/dt/MIB;
            d->write=(p.BytesWritten.QuadPart-a->BytesWritten.QuadPart)*1e7/dt/MIB;
        }
        d->prior=p;d->ready=TRUE;
}
static void readDrives(double now){
    if(!scanned)scanDrives();
    if(diskStamp && now-diskStamp<.24)return;
    diskStamp=now;
    double rd=0,wr=0,peak=0;BOOL any=FALSE;
    for(int i=0;i<diskCount;i++){
        Drive *d=drives+i;
        sampleDrive(d);
        if(isfinite(d->busy)){
            rd+=d->read;wr+=d->write;peak=fmax(peak,d->busy);any=TRUE;
        }
    }
    totalRead=any?rd:NAN;totalWrite=any?wr:NAN;maxBusy=any?peak:NAN;
}
