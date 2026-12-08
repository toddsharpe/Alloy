@echo off
rem reg.exe over keys of its own making under HKEY_CURRENT_USER\Software\AlloyWinTest, which it deletes before it ends
set K=HKCU\Software\AlloyWinTest\Reg
reg.exe delete HKCU\Software\AlloyWinTest /f >nul 2>&1
reg.exe add %K% /v text /d "hello there" /f
reg.exe add %K% /v number /t REG_DWORD /d 42 /f
reg.exe add %K% /v big /t REG_QWORD /d 1234567890123 /f
reg.exe add %K% /v bytes /t REG_BINARY /d 0102abff /f
reg.exe add %K% /v many /t REG_MULTI_SZ /d "one\0two\0three" /f
reg.exe add %K% /v expand /t REG_EXPAND_SZ /d "%%SystemRoot%%\x" /f
reg.exe add %K% /ve /d "the default" /f
reg.exe add %K%\Sub\Deeper /v inside /d value /f
echo == the key
reg.exe query %K%
echo == all below
reg.exe query %K% /s
echo == one value
reg.exe query %K% /v number
reg.exe query %K% /ve
reg.exe query %K% /v nothing
echo missing value: %errorlevel%
echo == search
reg.exe query %K% /s /f hello /d
reg.exe query %K% /s /f in /k /v
echo == copy and compare
reg.exe copy %K% %K%Copy /s /f
reg.exe compare %K% %K%Copy /s
echo the same: %errorlevel%
reg.exe add %K%Copy /v number /t REG_DWORD /d 43 /f
reg.exe compare %K% %K%Copy /s
echo different: %errorlevel%
echo == export, delete, import
reg.exe export %K% reg_out.reg /y
reg.exe delete %K% /f
reg.exe query %K%
echo after delete: %errorlevel%
reg.exe import reg_out.reg
reg.exe query %K% /s
echo == delete values
reg.exe delete %K% /v text /f
reg.exe delete %K% /v text /f
echo again: %errorlevel%
reg.exe delete %K% /va /f
reg.exe query %K%
reg.exe delete HKCU\Software\AlloyWinTest /f
reg.exe query HKCU\Software\AlloyWinTest
del reg_out.reg
