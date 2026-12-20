#pragma once
static void diskView(HDC dc){
    label(dc,134,85,220,22,white,0,L"Physical disks");
    label(dc,340,91,w-590,14,dim,0,L"Active time   ·   Last 60 seconds");
    if(!diskCount)label(dc,24,150,w-48,16,dim,0,L"No physical disks accessible. Check permissions and rescan.");
    int height=(h-230)/3;
    for(int i=0;i<3 && page*3+i<diskCount;i++){
        int id=page*3+i,y=132+i*(height+10);
        Drive *d=drives+id;
        card(dc,24,y,w-48,height);
        label(dc,42,y+10,235,17,blue,0,L"Disk %d   %ls",d->id,d->letters);
        label(dc,282,y+12,w-496,14,dim,0,L"%ls",d->name);
        label(dc,w-200,y+11,156,15,white,1,L"%ls",sizeText(d->size));
        const WCHAR *fields[]={L"Active",L"Read",L"Write",L"Queue"};
        int col=(w-80)/6;
        for(int k=0;k<4;k++){
            int left=42+k*col;
            label(dc,left,y+height/2-17,col,14,dim,0,L"%ls",fields[k]);
            const WCHAR *v=k==0?number(d->busy,1,L"%"):k==1?number(d->read,1,L" MiB/s"):
                k==2?number(d->write,1,L" MiB/s"):number(d->valid?d->queue:NAN,0,L"");
            label(dc,left,y+height/2+5,col,16,k==0?mint:white,0,L"%ls",v);
        }
        plot(dc,42+4*col,y+44,w-86-4*col,height-62,id,blue);
    }
    label(dc,24,h-80,w-48,14,dim,0,L"Queue counts outstanding requests. Overview shows the busiest disk and combined transfer rates.");
}
static void settingsView(HDC dc){
    label(dc,134,85,320,22,white,0,L"Monitoring settings");
    label(dc,617,91,w-642,14,saveFailed?gold:dim,1,saveFailed?L"Could not save your settings":temporary?L"Temporary settings":L"Preferences saved on this PC");
    card(dc,24,128,w-48,115);
    label(dc,44,138,w-90,17,mint,0,L"Live refresh");
    label(dc,170,176,85,15,dim,0,L"seconds");
    label(dc,44,212,w-88,14,invalidInterval?gold:dim,0,invalidInterval?
        L"Enter 0.01 to 60 seconds with up to three decimal places.":L"History follows live refresh. Hardware readings can repeat below 0.25 s. Batches stay in RAM.");
    card(dc,24,254,w-48,208);
    label(dc,44,267,w-230,18,blue,0,L"Session history");
    label(dc,44,291,w-230,13,dim,0,recording?L"Up to 2 hours or 16 MiB. Adaptive groups older readings after 5 and 30 minutes.":L"Recording disabled. Start recording to enable automatic recording on launch.");
    label(dc,44,320,106,15,white,0,L"In tray every");
    label(dc,44,355,w-90,14,dim,0,L"Include in history");
    label(dc,44,426,w-88,14,emptySelection?gold:dim,0,emptySelection?
        L"Keep at least one group or stop recording.":L"Batch sets when readings appear in History. Adaptive keeps averages, minima and maxima.");
    card(dc,24,474,w-48,75);
    label(dc,44,485,w-230,17,purple,0,L"Minimize to tray");
    label(dc,44,513,w-230,14,dim,0,L"Click the tray icon to restore. Right-click for Exit. Closing the window always clears history.");
}
#include "timeline.h"
