#pragma once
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
