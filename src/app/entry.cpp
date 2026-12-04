#include "app/studio_application.h"
#include "core/entry.h"

int core::entry()
{
    static myvoice::StudioApplication application;
    core::WindowInfo window_info;
    window_info.windowName = "MyVoice - Vocaloid Creator Studio";
    window_info.windowSize = {1360, 860};
    if (application.Initialize(window_info))
    {
        application.Update();
    }
    application.Destroy();
    return 0;
}
