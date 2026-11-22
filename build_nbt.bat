@echo off
rem SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
rem Builds the NBT Evo version of RemoteStartEnabler with QNX SDP 6.5.0 (QNX Momentics IDE 4.7) into dist\nbt\RemoteStart.
rem   build_nbt.bat              (QNX in C:\QNX650 or on the PATH)
rem   build_nbt.bat D:\QNX650
rem Note: the un-grey is EntryNav2-specific; the NBT build only reads/reports and reports "not supported" for un-grey.
setlocal
cd /d "%~dp0"
set QNXDIR=%~1
if "%QNXDIR%"=="" set QNXDIR=C:\QNX650
where qcc >nul 2>nul
if errorlevel 1 (
    if exist "%QNXDIR%\qnx650-env.bat" (
        call "%QNXDIR%\qnx650-env.bat"
    ) else (
        echo qcc not found and no %QNXDIR%\qnx650-env.bat - pass the QNX folder: build_nbt.bat D:\QNX650
        exit /b 1
    )
)
if not exist lib\NBT_evo_libs\libAppFramework.A.so goto nolibs
if not exist lib\NBT_evo_libs\libCoreFramework.A.so goto nolibs
set OUT=dist\nbt\RemoteStart
if not exist "%OUT%" mkdir "%OUT%"
qcc -Vgcc_ntoarmv7le_gpp -O2 -Wall -D_QNX_SOURCE -fPIC -I src -shared -Wl,-soname,libRemoteStart.so ^
    -o "%OUT%\libRemoteStart.so" src\remote_enabler.cpp ^
    lib\NBT_evo_libs\libAppFramework.A.so lib\NBT_evo_libs\libCoreFramework.A.so ^
    -Wl,--allow-shlib-undefined -lang-c++
if errorlevel 1 (
    echo [FAILED] qcc reported an error
    exit /b 1
)
for %%f in (RemoteStart.manifest RemoteStart.xml RemoteStart_ALL_Texts.zip RemoteStart_ALL_Images.zip) do copy /y %%f "%OUT%\" >nul
echo [DONE] %OUT% - copy its files to /opt/hmi/ID5/data/ro/Plugins/RemoteStart on the head unit
exit /b 0
:nolibs
echo put libAppFramework.A.so and libCoreFramework.A.so from the car (/opt/hmi/ID5/lib) into lib\NBT_evo_libs
exit /b 1