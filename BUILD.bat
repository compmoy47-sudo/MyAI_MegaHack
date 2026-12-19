@echo off
setlocal
where geode >nul 2>nul
if errorlevel 1 (
  echo ERROR: Geode CLI was not found.
  echo Install the Geode CLI and SDK: https://docs.geode-sdk.org/
  exit /b 1
)
geode build
if errorlevel 1 (
  echo Build failed. See the error output above.
  exit /b 1
)
echo Build completed. Check the build output for MyAI_MegaHack.geode.
