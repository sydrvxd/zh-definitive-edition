@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d F:\ZH-LAN-Build\pics
rc /nologo pictures.rc
cl /nologo /c /O2 /fp:fast /arch:AVX2 /MT conv_avx.cpp
cl /nologo /O2 /fp:fast /MT /EHsc /D_CRT_SECURE_NO_WARNINGS pictures.cpp conv_sse.cpp conv_avx.obj pictures.res /Fe:ZHLanPictures.exe /link /SUBSYSTEM:CONSOLE
