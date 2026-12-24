if exist Akelpad.exe del Akelpad.exe
windres akelpad.rc -O coff akelpad.res
g++ *.cpp -o Akelpad.exe -lcomctl32 -lGdi32 -lComdlg32 -s -mwindows akelpad.res
pause
