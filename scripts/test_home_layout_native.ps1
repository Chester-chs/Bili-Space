$ErrorActionPreference='Stop'
Set-Location (Split-Path $PSScriptRoot -Parent)
& .tools/zig/zig-windows-x86_64-0.13.0/zig.exe c++ tests/home-layout-native.cpp -std=c++20 -O0 -target x86_64-windows-gnu -municode -DUNICODE -D_UNICODE -DNOMINMAX -Ivendor -luser32 -o verification/home-layout-native.exe
if ($LASTEXITCODE) { throw 'Home layout native test build failed' }
& verification/home-layout-native.exe
if ($LASTEXITCODE) { throw 'Home layout native test failed' }
