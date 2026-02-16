@echo off
REM Build script for AIVory JVMTI Agent (Windows)
REM Requires: Visual Studio Build Tools or MinGW

if "%JAVA_HOME%"=="" (
    echo ERROR: JAVA_HOME is not set
    echo Set JAVA_HOME to your JDK installation, e.g.:
    echo   set JAVA_HOME=C:\Program Files\Java\jdk-17
    exit /b 1
)

echo Building AIVory JVMTI Agent...
echo JAVA_HOME: %JAVA_HOME%

REM Create output directory
if not exist "build" mkdir build

REM Try MSVC first
where cl >nul 2>nul
if %errorlevel% == 0 (
    echo Using MSVC compiler...
    cl /LD /O2 ^
        /I"%JAVA_HOME%\include" ^
        /I"%JAVA_HOME%\include\win32" ^
        /Fobuild\ ^
        /Febuild\aivory_jvmti.dll ^
        src\aivory_jvmti.c
    if %errorlevel% == 0 (
        echo SUCCESS: Built build\aivory_jvmti.dll
        exit /b 0
    )
)

REM Try MinGW/GCC
where gcc >nul 2>nul
if %errorlevel% == 0 (
    echo Using GCC compiler...
    gcc -shared -O2 ^
        -I"%JAVA_HOME%\include" ^
        -I"%JAVA_HOME%\include\win32" ^
        -o build\aivory_jvmti.dll ^
        src\aivory_jvmti.c
    if %errorlevel% == 0 (
        echo SUCCESS: Built build\aivory_jvmti.dll
        exit /b 0
    )
)

echo ERROR: No C compiler found. Install Visual Studio Build Tools or MinGW.
exit /b 1
