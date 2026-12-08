@echo off
rem The null device as scripts use it: output and errors sent nowhere, a program reading its end, an empty file copied from it, and the old test for a directory
echo hidden> nul
echo shown
dir /b nosuchfile.xyz 2> nul
echo after the error
type nul
echo typed nothing
copy nul empty.txt > nul
for %%f in (empty.txt) do echo empty.txt holds %%~zf bytes
del empty.txt
if exist nul (echo nul is there) else (echo nul is not there)
if exist corpus\nul (echo and in a directory) else (echo but not in a directory)
if exist nowhere\nul (echo and in a missing one) else (echo but not in a missing directory)
sort.exe < nul
echo sorted nothing
findstr.exe fox corpus\fox.txt > nul && echo found quietly
findstr.exe zebra corpus\fox.txt > nul 2>&1 || echo missed quietly
set answer=
set /p answer=< nul
if defined answer (echo answered) else (echo no answer)
.\hello_mt.exe > nul
echo hello ended with %errorlevel%
(echo one& echo two) > NUL
echo three >> nul
.\hello_mt.exe 2> nul | findstr.exe /c:"lo" > nul && echo piped quietly
if exist nul.txt echo a file named nul.txt was left
dir /b /a-d | findstr.exe /b /i "nul" > nul && echo a file named nul was left
echo done
