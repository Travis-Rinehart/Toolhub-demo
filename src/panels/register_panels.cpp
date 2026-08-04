#include "panels/register_panels.h"
#include "panels/naming_panel.h"
#include "panels/lighting_panel.h"
#include "tool_hub.h"

void RegisterAllToolHubPanels() {
    ToolHubRegisterPanel(MakeNamingPanel());
    ToolHubRegisterPanel(MakeLightingPanel());
}
