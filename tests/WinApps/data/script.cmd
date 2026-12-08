@echo off
setlocal enabledelayedexpansion
echo args: %1 %~2 [%*]
set count=0
for %%f in (corpus\*.txt) do set /a count+=1
echo files: %count%
set name=world
echo hello %name:o=0% %name:~0,3%
if "%1"=="one" (echo first is one) else (echo first is not one)
call :sub alpha beta
goto :done
echo skipped
:sub
echo sub got %1 and %2
exit /b 0
:done
for /l %%n in (1,1,3) do echo n=%%n
set /a total=6*7+0x10
echo total !total!
if errorlevel 1 echo error level set
endlocal
exit /b 5
