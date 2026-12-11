@echo off
chcp 65001 >nul
cd /d "%~dp0"

set RES_FILE=

where g++ >nul 2>&1
if %errorlevel%==0 (
    echo Compiling with g++...
    if exist app.rc (
        where windres >nul 2>&1
        if %errorlevel%==0 (
            windres app.rc -O coff -o app.res
            if errorlevel 1 (
                echo Resource compilation failed.
                pause
                exit /b 1
            )
            set RES_FILE=app.res
        )
    )
    g++ -std=c++17 -O2 -Wall -Wextra -static -static-libgcc -static-libstdc++ main.cpp %RES_FILE% -o AgyLauncher.exe
    if %errorlevel%==0 (
        echo Build succeeded: AgyLauncher.exe
    ) else (
        echo Build failed.
    )
    pause
    exit /b %errorlevel%
)

where cl >nul 2>&1
if %errorlevel%==0 (
    echo Compiling with MSVC cl...
    if exist app.rc (
        where rc >nul 2>&1
        if %errorlevel%==0 (
            rc app.rc
            if errorlevel 1 (
                echo Resource compilation failed.
                pause
                exit /b 1
            )
            set RES_FILE=app.res
        )
    )
    cl /std:c++17 /O2 /EHsc /utf-8 main.cpp %RES_FILE% /Fe:AgyLauncher.exe
    if %errorlevel%==0 (
        echo Build succeeded: AgyLauncher.exe
    ) else (
        echo Build failed.
    )
    pause
    exit /b %errorlevel%
)

echo Error: No C++ compiler ^(g++ or cl^) found in PATH.
pause
exit /b 1
