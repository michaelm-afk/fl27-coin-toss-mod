@echo off
setlocal EnableExtensions DisableDelayedExpansion
title Coin Toss Mod 1.0.0 - Install
echo.
echo  Coin Toss Mod 1.0.0 - installer
echo  Made for SP Football Life 2027 v1.2. Changes only files inside your FL folder.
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
if not exist "%INI%" goto noIni
if not exist "%PKG%SiderAddons\modules\Muenzwurf.lua" goto noPkg
echo  FL folder: %FLDIR%

tasklist /FI "IMAGENAME eq FL_2027.exe" 2>nul | "%SystemRoot%\System32\find.exe" /I "FL_2027.exe" >nul && goto running
tasklist /FI "IMAGENAME eq sider.exe" 2>nul | "%SystemRoot%\System32\find.exe" /I "sider.exe" >nul && goto running

if exist "%INI%.cointoss-backup" goto backupKept
copy /Y "%INI%" "%INI%.cointoss-backup" >nul || goto copyfail
echo  Backup created: SiderAddons\sider.ini.cointoss-backup
goto backupDone
:backupKept
echo  Backup already exists, kept: SiderAddons\sider.ini.cointoss-backup
:backupDone

if not exist "%FLDIR%\SiderAddons\modules" mkdir "%FLDIR%\SiderAddons\modules" || goto copyfail
if not exist "%FLDIR%\SiderAddons\content\muenzwurf" mkdir "%FLDIR%\SiderAddons\content\muenzwurf" || goto copyfail
copy /Y "%PKG%SiderAddons\modules\Muenzwurf.lua" "%FLDIR%\SiderAddons\modules\" >nul || goto copyfail
copy /Y "%PKG%SiderAddons\content\muenzwurf\*" "%FLDIR%\SiderAddons\content\muenzwurf\" >nul || goto copyfail
echo  Copied: SiderAddons\modules\Muenzwurf.lua
echo  Copied: SiderAddons\content\muenzwurf\ (4 files)

rem Edit sider.ini: add the module line once, enable LuaJIT extensions. Byte-exact (raw bytes, keeps BOM, encoding and line endings).
set "CTM_INI=%INI%"
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -NonInteractive -Command "try{$p=$env:CTM_INI;$e=[Text.Encoding]::GetEncoding(28591);$t=$e.GetString([IO.File]::ReadAllBytes($p));$bom='';$bm=[string][char]0xEF+[char]0xBB+[char]0xBF;if($t.StartsWith($bm)){$bom=$bm;$t=$t.Substring(3)};$crlf=[string][char]13+[char]10;$nl=[string][char]10;if($t.Contains($crlf)){$nl=$crlf};$q=[string][char]34;$L=New-Object System.Collections.Generic.List[string];$L.AddRange([string[]]($t -split '\r?\n'));$have=$false;foreach($x in $L){if($x -match ('^\s*lua\.module\s*=\s*'+$q+'Muenzwurf\.lua'+$q)){$have=$true}};if($have){Write-Host '  sider.ini: module line already present (unchanged)'}else{$i=-1;$j=-1;for($k=0;$k -lt $L.Count;$k++){if($L[$k] -match ('^\s*lua\.module\s*=\s*'+$q+'common\\')){$i=$k};if($L[$k] -match '^\s*lua\.module\s*='){$j=$k}};if($i -lt 0){$i=$j};$ind='';if($i -ge 0){$ind=[regex]::Match($L[$i],'^\s*').Value};$line=$ind+'lua.module = '+$q+'Muenzwurf.lua'+$q;if($i -ge 0){$L.Insert($i+1,$line)}elseif($L.Count -gt 0 -and $L[$L.Count-1] -eq ''){$L.Insert($L.Count-1,$line)}else{$L.Add($line)};Write-Host ('  sider.ini: added  '+$line.Trim())};$f=-1;for($k=0;$k -lt $L.Count;$k++){if($L[$k] -match '^\s*luajit\.ext\.enabled\s*='){$f=$k}};if($f -ge 0){if($L[$f] -match '^\s*luajit\.ext\.enabled\s*=\s*1\s*$'){Write-Host '  sider.ini: luajit.ext.enabled = 1 already set (unchanged)'}else{$L[$f]=[regex]::Match($L[$f],'^\s*').Value+'luajit.ext.enabled = 1';Write-Host '  sider.ini: set luajit.ext.enabled = 1'}}else{$s=-1;for($k=0;$k -lt $L.Count;$k++){if($L[$k] -match '^\s*\[sider\]'){$s=$k}};$L.Insert($s+1,'luajit.ext.enabled = 1');Write-Host '  sider.ini: added luajit.ext.enabled = 1'};$n=[string]::Join($nl,[string[]]$L);if($n -ne $t){[IO.File]::WriteAllBytes($p,$e.GetBytes($bom+$n))};exit 0}catch{Write-Host ('  ERROR editing sider.ini: '+$_);exit 1}"
if errorlevel 1 goto inifail

echo.
echo  DONE. Coin Toss Mod is installed.
echo  Now put your own European ISS ROM file into a "roms" folder or simply into the FL main folder:
echo    %FLDIR%\roms\   or   %FLDIR%\   (subfolders are found too)
echo  See README.md for the file names. Without a ROM the game plays as normal (no coin toss).
echo  To remove the mod, run UNINSTALL.bat.
goto end

:noExe
echo  ERROR: FL_2027.exe not found in that folder.
goto askDir
:noIni
echo  ERROR: SiderAddons\sider.ini not found. Is Sider installed in this FL folder?
goto fail
:noPkg
echo  ERROR: mod files missing. Unpack the whole ZIP and run INSTALL.bat from the unpacked folder.
goto fail
:running
echo  ERROR: FL_2027.exe or sider.exe is running. Close the game and Sider, then run INSTALL.bat again.
goto fail
:copyfail
echo  ERROR: copying files failed. Nothing in sider.ini was changed.
goto fail
:inifail
echo  ERROR: sider.ini could not be edited. Your backup is SiderAddons\sider.ini.cointoss-backup.
echo  Add the line   lua.module = "Muenzwurf.lua"   manually (see INSTALL.txt).
goto fail
:fail
echo.
echo  Installation NOT completed.
:end
echo.
pause
endlocal

exit /b

:addCand
set /a N+=1
set "CAND%N%=%~1"
exit /b
