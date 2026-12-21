@echo off

:: You might need to change this path to point to your Visual Studio installation's MSBuild.exe
set msbuildPathCom="C:\Program Files (x86)\MSBuild\12.0\Bin\MSBuild.exe"
set msbuildPathPro="C:\Program Files (x86)\MSBuild\12.0\Bin\amd64\MSBuild.exe"

if exist %msbuildPathPro% (
	set msbuildPath=%msbuildPathPro%
) else (
	set msbuildPath=%msbuildPathCom%
)

if not exist %msbuildPath% (
	echo Error: No Visual Studio 2013 installation found
	pause
	exit /b 1
)

echo Using Visual Studio installation: %msbuildPath%
echo.
