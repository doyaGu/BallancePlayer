# Microsoft Developer Studio Project File - Name="Player" - Package Owner=<4>
# Microsoft Developer Studio Generated Build File, Format Version 6.00
# ** DO NOT EDIT **

# TARGTYPE "Win32 (x86) Application" 0x0101

CFG=Player - Win32 Debug
!MESSAGE This is not a valid makefile. To build this project using NMAKE,
!MESSAGE use the Export Makefile command and run
!MESSAGE 
!MESSAGE NMAKE /f "Player.mak".
!MESSAGE 
!MESSAGE You can specify a configuration when running NMAKE
!MESSAGE by defining the macro CFG on the command line. For example:
!MESSAGE 
!MESSAGE NMAKE /f "Player.mak" CFG="Player - Win32 Debug"
!MESSAGE 
!MESSAGE Possible choices for configuration are:
!MESSAGE 
!MESSAGE "Player - Win32 Release" (based on "Win32 (x86) Application")
!MESSAGE "Player - Win32 Debug" (based on "Win32 (x86) Application")
!MESSAGE 

# Begin Project
# PROP AllowPerConfigDependencies 0
# PROP Scc_ProjName ""
# PROP Scc_LocalPath ""
CPP=cl.exe
MTL=midl.exe
RSC=rc.exe

!IF  "$(CFG)" == "Player - Win32 Release"

# PROP BASE Use_MFC 0
# PROP BASE Use_Debug_Libraries 0
# PROP BASE Output_Dir "Release"
# PROP BASE Intermediate_Dir "Release"
# PROP BASE Target_Dir ""
# PROP Use_MFC 0
# PROP Use_Debug_Libraries 0
# PROP Output_Dir "Release"
# PROP Intermediate_Dir "Release"
# PROP Ignore_Export_Lib 0
# PROP Target_Dir ""
# ADD BASE CPP /nologo /W3 /GX /O2 /D "WIN32" /D "NDEBUG" /D "_WINDOWS" /D "_MBCS" /Yu"stdafx.h" /FD /c
# ADD CPP /nologo /W3 /GX /O2 /I "$(INTDIR)" /I "include" /D "WIN32" /D "NDEBUG" /D "_WINDOWS" /D "UNICODE" /D "_UNICODE" /D "BALLANCE_PLAYER_HOST_EXPORTS" /FD /c
# SUBTRACT CPP /YX /Yc /Yu
# ADD BASE MTL /nologo /D "NDEBUG" /mktyplib203 /win32
# ADD MTL /nologo /D "NDEBUG" /mktyplib203 /win32
# ADD BASE RSC /l 0x804 /d "NDEBUG"
# ADD RSC /l 0x409 /d "NDEBUG"
BSC32=bscmake.exe
# ADD BASE BSC32 /nologo
# ADD BSC32 /nologo
LINK32=link.exe
# ADD BASE LINK32 kernel32.lib user32.lib gdi32.lib winspool.lib comdlg32.lib advapi32.lib shell32.lib ole32.lib oleaut32.lib uuid.lib odbc32.lib odbccp32.lib /nologo /subsystem:windows /machine:I386
# ADD LINK32 CK2.lib VxMath.lib kernel32.lib user32.lib gdi32.lib shell32.lib delayimp.lib /nologo /subsystem:windows /machine:I386 /out:"Bin/Player.exe" /delayload:CK2.dll /delayload:VxMath.dll
# SUBTRACT LINK32 /pdb:none

!ELSEIF  "$(CFG)" == "Player - Win32 Debug"

# PROP BASE Use_MFC 0
# PROP BASE Use_Debug_Libraries 1
# PROP BASE Output_Dir "Debug"
# PROP BASE Intermediate_Dir "Debug"
# PROP BASE Target_Dir ""
# PROP Use_MFC 0
# PROP Use_Debug_Libraries 1
# PROP Output_Dir "Debug"
# PROP Intermediate_Dir "Debug"
# PROP Ignore_Export_Lib 0
# PROP Target_Dir ""
# ADD BASE CPP /nologo /W3 /Gm /GX /ZI /Od /D "WIN32" /D "_DEBUG" /D "_WINDOWS" /D "_MBCS" /Yu"stdafx.h" /FD /GZ /c
# ADD CPP /nologo /W3 /Gm /GX /ZI /Od /I "$(INTDIR)" /I "include" /D "WIN32" /D "_DEBUG" /D "_WINDOWS" /D "UNICODE" /D "_UNICODE" /D "BALLANCE_PLAYER_HOST_EXPORTS" /FR /FD /GZ /c
# SUBTRACT CPP /YX /Yc /Yu
# ADD BASE MTL /nologo /D "_DEBUG" /mktyplib203 /win32
# ADD MTL /nologo /D "_DEBUG" /mktyplib203 /win32
# ADD BASE RSC /l 0x804 /d "_DEBUG"
# ADD RSC /l 0x409 /d "_DEBUG"
BSC32=bscmake.exe
# ADD BASE BSC32 /nologo
# ADD BSC32 /nologo
LINK32=link.exe
# ADD BASE LINK32 kernel32.lib user32.lib gdi32.lib winspool.lib comdlg32.lib advapi32.lib shell32.lib ole32.lib oleaut32.lib uuid.lib odbc32.lib odbccp32.lib /nologo /subsystem:windows /debug /machine:I386 /pdbtype:sept
# ADD LINK32 CK2.lib VxMath.lib kernel32.lib user32.lib gdi32.lib shell32.lib delayimp.lib /nologo /subsystem:windows /debug /machine:I386 /out:"Bin/Player.exe" /pdbtype:sept /delayload:CK2.dll /delayload:VxMath.dll
# SUBTRACT LINK32 /pdb:none

!ENDIF 

# Begin Target

# Name "Player - Win32 Release"
# Name "Player - Win32 Debug"
# Begin Group "Source Files"

# PROP Default_Filter "cpp;c;cxx;rc;def;r;odl;idl;hpj;bat"
# Begin Source File

SOURCE=.\src\CmdlineParser.cpp
# End Source File
# Begin Source File

SOURCE=.\src\GameConfig.cpp
# End Source File
# Begin Source File

SOURCE=.\src\GamePlayer.cpp
# End Source File
# Begin Source File

SOURCE=.\src\Installation.cpp
# End Source File
# Begin Source File

SOURCE=.\src\HostApi.cpp
# End Source File
# Begin Source File

SOURCE=.\src\Hotfix.cpp
# End Source File
# Begin Source File

SOURCE=.\src\Logger.cpp
# End Source File
# Begin Source File

SOURCE=.\src\Player.cpp
# End Source File
# Begin Source File

SOURCE=.\src\PlayerOptions.cpp
# End Source File
# Begin Source File

SOURCE=.\src\Splash.cpp
# End Source File
# Begin Source File

SOURCE=.\src\Utils.cpp
# End Source File
# End Group
# Begin Group "Header Files"

# PROP Default_Filter "h;hpp;hxx;hm;inl"
# Begin Source File

SOURCE=.\src\CmdlineParser.h
# End Source File
# Begin Source File

SOURCE=.\src\config.h
# End Source File
# Begin Source File

SOURCE=.\src\GameConfig.h
# End Source File
# Begin Source File

SOURCE=.\src\GameInfo.h
# End Source File
# Begin Source File

SOURCE=.\src\GamePlayer.h
# End Source File
# Begin Source File

SOURCE=.\src\Installation.h
# End Source File
# Begin Source File

SOURCE=.\src\HostApi.h
# End Source File
# Begin Source File

SOURCE=.\include\BallancePlayer\HostApi.h
# End Source File
# Begin Source File

SOURCE=.\src\InterfaceManager.h
# End Source File
# Begin Source File

SOURCE=.\src\Logger.h
# End Source File
# Begin Source File

SOURCE=.\src\PlayerOptions.h
# End Source File
# Begin Source File

SOURCE=.\src\resource.h
# End Source File
# Begin Source File

SOURCE=.\src\ScriptUtils.h
# End Source File
# Begin Source File

SOURCE=.\src\Splash.h
# End Source File
# Begin Source File

SOURCE=.\src\Utils.h
# End Source File
# End Group
# Begin Group "Resource Files"

# PROP Default_Filter "ico;cur;bmp;dlg;rc2;rct;bin;rgs;gif;jpg;jpeg;jpe"
# Begin Source File

SOURCE=.\src\Player.ico
# End Source File
# Begin Source File

SOURCE=.\src\Player.rc
# End Source File
# End Group
# Begin Source File

SOURCE=.\VERSION
# Begin Custom Build - Generate Player version from VERSION
InputPath=.\VERSION

".\src\PlayerVersion.vc6.rc" : "$(SOURCE)" ".\src\PlayerVersion.rc.in" "$(INTDIR)" "$(OUTDIR)"
	powershell -NoProfile -ExecutionPolicy Bypass -File ".\scripts\generate-player-version-rc.ps1" -Template ".\src\PlayerVersion.rc.in" -Output ".\src\PlayerVersion.vc6.rc" -VersionFile ".\VERSION"

"$(INTDIR)\config.h" : "$(SOURCE)" ".\src\config.h.in" "$(INTDIR)" "$(OUTDIR)"
	powershell -NoProfile -ExecutionPolicy Bypass -File ".\scripts\generate-player-version-rc.ps1" -Template ".\src\config.h.in" -Output "$(INTDIR)\config.h" -VersionFile ".\VERSION"

# End Custom Build
# End Source File
# End Target
# End Project
