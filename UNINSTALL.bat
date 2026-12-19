@echo off
setlocal EnableExtensions DisableDelayedExpansion
title Coin Toss Mod 1.0.0 - Uninstall
echo.
echo  Coin Toss Mod 1.0.0 - uninstaller
echo  Changes only files inside your FL folder. The sider.ini backup is kept.
echo.

set "PKG=%~dp0"
set "FLDIR="
set "N=0"

rem 1) This folder and up to 4 parent folders (covers a doubled ZIP folder or a ZIP unpacked inside the FL folder).
for %%U in ("." ".." "..\.." "..\..\.." "..\..\..\..") do if not defined FLDIR if exist "%PKG%%%~U\FL_2027.exe" if exist "%PKG%%%~U\SiderAddons\sider.ini" for %%I in ("%PKG%%%~U") do set "FLDIR=%%~fI"
if not defined FLDIR goto search
echo  FL 2027 found: %FLDIR%
set "ANS="
set /p "ANS=  Use this folder? (Y/N): "
if /I "%ANS%"=="Y" goto haveDir
if /I "%ANS%"=="J" goto haveDir
set "FLDIR="

:search
rem 2) Short search in common places on local hard disks (max. 2 folder levels below each place, no full disk scan).
echo  Searching for FL 2027 in common folders on your local drives ...
for /f "usebackq delims=" %%P in (`%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe -NoProfile -NonInteractive -Command "$ErrorActionPreference='SilentlyContinue';$seen=New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase);$roots=@();if($env:CTM_SEARCH_ROOTS){$roots=$env:CTM_SEARCH_ROOTS.Split(';')}else{foreach($v in [IO.DriveInfo]::GetDrives()){if($v.DriveType -eq 'Fixed' -and $v.IsReady){$x=$v.Name;$roots+=@($x,($x+'Games'),($x+'Spiele'),($x+'Program Files'),($x+'Program Files (x86)'))}}};foreach($b in $roots){if($b -and (Test-Path -LiteralPath $b)){foreach($f in Get-ChildItem -LiteralPath $b -Filter FL_2027.exe -File -Depth 2){$d=$f.DirectoryName;if((Test-Path -LiteralPath (Join-Path $d 'SiderAddons\sider.ini')) -and $seen.Add($d)){Write-Output $d}}}}"`) do call :addCand "%%P"
if "%N%"=="0" goto askDir
if "%N%"=="1" goto oneHit
echo  Several FL 2027 folders found:
set "I=0"
:listLoop
set /a I+=1
if %I% gtr %N% goto pick
call echo    %I%: %%CAND%I%%%
goto listLoop
:pick
set "SEL="
set /p "SEL=  Type the number of your FL folder, or 0 to type the path yourself: "
if not defined SEL goto pick
echo %SEL%| "%SystemRoot%\System32\findstr.exe" /R "^[0-9][0-9]*$" >nul || goto pick
if %SEL% gtr %N% goto pick
if "%SEL%"=="0" goto askDir
call set "FLDIR=%%CAND%SEL%%%"
goto haveDir
:oneHit
set "FLDIR=%CAND1%"
echo  FL 2027 found: %FLDIR%
set "ANS="
set /p "ANS=  Use this folder? (Y/N): "
if /I "%ANS%"=="Y" goto haveDir
if /I "%ANS%"=="J" goto haveDir

:askDir
set "FLDIR="
set /p "FLDIR=  Type or paste your FL 2027 folder (the one with FL_2027.exe) and press Enter: "
if not defined FLDIR goto askDir
set "FLDIR=%FLDIR:"=%"
if "%FLDIR:~-1%"=="\" set "FLDIR=%FLDIR:~0,-1%"

:haveDir
set "INI=%FLDIR%\SiderAddons\sider.ini"
if not exist "%FLDIR%\FL_2027.exe" goto noExe
echo  FL folder: %FLDIR%

tasklist /FI "IMAGENAME eq FL_2027.exe" 2>nul | "%SystemRoot%\System32\find.exe" /I "FL_2027.exe" >nul && goto running
tasklist /FI "IMAGENAME eq sider.exe" 2>nul | "%SystemRoot%\System32\find.exe" /I "sider.exe" >nul && goto running

if not exist "%INI%" goto noIniLine
rem Remove every lua.module line for Muenzwurf.lua (also commented ones). Byte-exact (raw bytes, keeps BOM, encoding and line endings).
set "CTM_INI=%INI%"
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -NonInteractive -Command "try{$p=$env:CTM_INI;$e=[Text.Encoding]::GetEncoding(28591);$t=$e.GetString([IO.File]::ReadAllBytes($p));$bom='';$bm=[string][char]0xEF+[char]0xBB+[char]0xBF;if($t.StartsWith($bm)){$bom=$bm;$t=$t.Substring(3)};$crlf=[string][char]13+[char]10;$nl=[string][char]10;if($t.Contains($crlf)){$nl=$crlf};$q=[string][char]34;$L=New-Object System.Collections.Generic.List[string];$n=0;foreach($x in [string[]]($t -split '\r?\n')){if($x -match ('^\s*;?\s*lua\.module\s*=\s*'+$q+'Muenzwurf\.lua'+$q+'\s*$')){$n++}else{$L.Add($x)}};if($n -gt 0){[IO.File]::WriteAllBytes($p,$e.GetBytes($bom+[string]::Join($nl,[string[]]$L)));Write-Host ('  sider.ini: removed the Muenzwurf.lua line ('+$n+'x)')}else{Write-Host '  sider.ini: no Muenzwurf.lua line found (unchanged)'};exit 0}catch{Write-Host ('  ERROR editing sider.ini: '+$_);exit 1}"
if errorlevel 1 goto inifail
goto files
:noIniLine
echo  sider.ini not found - skipped.

:files
if exist "%FLDIR%\SiderAddons\modules\Muenzwurf.lua" del /F /Q "%FLDIR%\SiderAddons\modules\Muenzwurf.lua" && echo  Deleted: SiderAddons\modules\Muenzwurf.lua
if exist "%FLDIR%\SiderAddons\content\muenzwurf\" rmdir /S /Q "%FLDIR%\SiderAddons\content\muenzwurf" && echo  Deleted: SiderAddons\content\muenzwurf\
if exist "%FLDIR%\FL27-Muenzwurf-Daten\" rmdir /S /Q "%FLDIR%\FL27-Muenzwurf-Daten" && echo  Deleted: FL27-Muenzwurf-Daten\ (cached scene states, logs)
if exist "%INI%.cointoss-backup" echo  Kept backup: SiderAddons\sider.ini.cointoss-backup
echo.
echo  DONE. Coin Toss Mod is removed. Your ROM files were not touched. luajit.ext.enabled was left as it is.
goto end

:noExe
echo  ERROR: FL_2027.exe not found in that folder.
goto askDir
:running
echo  ERROR: FL_2027.exe or sider.exe is running. Close the game and Sider, then run UNINSTALL.bat again.
goto fail
:inifail
echo  ERROR: sider.ini could not be edited. Nothing was deleted.
goto fail
:fail
echo.
echo  Uninstall NOT completed.
:end
echo.
pause
endlocal

exit /b

:addCand
set /a N+=1
set "CAND%N%=%~1"
exit /b
