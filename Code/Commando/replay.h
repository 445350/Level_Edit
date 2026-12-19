// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.
#pragma once
class DialogBaseClass;
namespace Replay {
enum { MenuButton=48000, BrowserDialog=48001, BrowserList=48002, PlayButton=48003, RefreshButton=48004, BrowserStatus=48005 };
void Add_Menu_Entry(DialogBaseClass* dialog, int quitButton);
void Show_Browser();
void Menu_Frame();
void Command(const char* command);
void Capture(float seconds);
bool Tick(float seconds);
bool Playing();
bool Play_Announcement(int soundDefinition);
bool Announcements_Enabled();
bool Viewer_Only();
bool Free_Camera();
void Render_Controls();
bool Recording();
const char* Recording_Name();
bool Playback_Pending();
void Begin_Level();
void Stop();
void Render();
}

namespace Replay { void Leave_Shared_Session(); }

namespace Replay { void Shared_Frame(); }

namespace Replay { void Shared_Test_Camera_Offset(); }
