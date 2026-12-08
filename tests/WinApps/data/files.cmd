@echo off
setlocal
if exist many rd /s /q many
mkdir many
for /l %%i in (1,1,20) do echo file %%i> many\f%%i.txt
set count=0
for %%f in (many\*.txt) do set /a count+=1 >nul
echo made %count%
copy many\f7.txt many\copy.txt
type many\copy.txt
ren many\copy.txt renamed.txt
if exist many\renamed.txt echo renamed
if not exist many\copy.txt echo old name gone
move many\renamed.txt many\moved.txt
dir /b many\m*
for /f "tokens=1,2" %%a in (many\f3.txt) do echo read %%a and %%b
pushd many
for %%d in (.) do echo in %%~nxd
popd
for %%d in (.) do if not "%%~nxd"=="many" echo back
echo appended>> many\f1.txt
for /f "delims=" %%l in ('type many\f1.txt ^| sort.exe /r') do echo line %%l
del /q many\*.txt
rd many
if not exist many echo removed
call data\called.cmd from files
echo called gave %errorlevel%
endlocal
