@echo off
setlocal
cd /d "%~dp0"
where docker >nul 2>nul
if errorlevel 1 (
    echo [ERROR] Docker was not found on PATH.
    echo Install Docker Desktop from https://www.docker.com/products/docker-desktop/
    pause
    exit /b 1
)
echo Building Docker toolchain image (first run only)...
docker build -t spyro-psx2ctr-builder .
if errorlevel 1 (
    echo [ERROR] Docker image build failed. Make sure Docker Desktop is running.
    pause
    exit /b 1
)
echo Running Spyro (N3DS) build inside Docker...
docker run --rm -v "%CD%:/work" spyro-psx2ctr-builder --fetch-runner %*
set RC=%ERRORLEVEL%
if not "%RC%"=="0" (
    echo.
    echo Build failed with exit code %RC%.
)
pause
exit /b %RC%
