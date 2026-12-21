@echo on
call ..\..\..\..\framework\external\get_msbuild_path-2013.bat

pushd ..\..

:: Make sure the Release build is up-to-date
%msbuildPath% build\_vstudio\sonic3air-PS3\sonic3air-PS3.sln /property:Configuration=Release /property:Platform=PS3 -verbosity:minimal

:: Build data packages and meta data
move "build\_vstudio\sonic3air-PS3\PS3_Release\sonic3air.elf" "build\_ps3"

pushd build\_ps3

call cex.bat no_pause
set destDir=SONIC3AIR
set outputDir=%destDir%\USRDIR

:: Preparations
rmdir "%destDir%" /s /q
mkdir "%outputDir%

move "EBOOT.BIN"             "%outputDir%"
copy "..\..\___internal\icon\ps3\ICON0.PNG"   "%destDir%"
copy "..\..\___internal\icon\ps3\PARAM.SFO"   "%destDir%"
copy "..\..\___internal\icon\ps3\PIC1.PNG"    "%destDir%"
copy "..\..\___internal\icon\ps3\PS3LOGO.DAT" "%destDir%"
xcopy "..\..\datacompiled" "%outputDir%\data\" /E /I /Y

call pkg.bat no_pause

rename "UP0001-SONIC3AIR_00-0000000000000000.pkg" "sonic3air.pkg"

copy "sonic3air.pkg" "../.."

:: Done
pause
