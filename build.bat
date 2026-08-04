@echo off
REM build.bat - compiles ToolHub.zmp
REM
REM Just double-click this file (or run it from a Command Prompt).
REM It finds Visual Studio's compiler automatically and builds the plugin.
REM The finished file, ToolHub.zmp, appears in this same folder.

setlocal

set VCVARS="C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
if not exist %VCVARS% (
    echo Could not find Visual Studio 2022 at the expected location.
    echo Edit build.bat and fix the VCVARS path near the top of the file.
    pause
    exit /b 1
)

call %VCVARS% >nul

echo Compiling ToolHub.zmp ...
cl.exe /nologo /EHsc /std:c++17 /W3 /O2 /I include /LD ^
    src\module.cpp src\auto_name_tool.cpp src\trigger_rename.cpp ^
    src\tool_hub_window.cpp src\hub_theme.cpp src\panels\register_panels.cpp ^
    src\panels\naming_panel.cpp src\panels\lighting_panel.cpp ^
    src\trigger_paste.cpp src\trigger_lighting.cpp src\angle_dialog.cpp ^
    src\lighting_rotation.cpp src\lighting_mesh_scale.cpp src\transform_debug.cpp src\carcols_editor.cpp ^
    src\rotation_debug_monitor.cpp src\proc_params.cpp src\selection_sync.cpp src\crash_trace.cpp src\diag.cpp src\ui_dispatch.cpp ^
    /link lib\ZModeler3.lib user32.lib gdi32.lib dwmapi.lib uxtheme.lib comdlg32.lib comctl32.lib psapi.lib shell32.lib /OUT:ToolHub.zmp

if errorlevel 1 (
    echo.
    echo BUILD FAILED - see errors above.
    pause
    exit /b 1
)

del /q *.obj *.exp *.lib 2>nul

echo.
echo Build succeeded: ToolHub.zmp
echo Copy that file into your ZModeler "Plugins" folder and (re)start ZModeler.
pause
