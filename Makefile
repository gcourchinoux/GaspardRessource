# Visual Studio 2010 x86 command prompt. NMAKE /f Makefile [CFG=Debug]
!IFNDEF CFG
CFG=Release
!ENDIF

!IF "$(CFG)" == "Debug"
OPT=/Od /Zi /MTd
LINKOPT=/DEBUG
!ELSEIF "$(CFG)" == "Release"
OPT=/O2 /MT /DNDEBUG
LINKOPT=/OPT:REF /OPT:ICF
!ELSE
!ERROR CFG must be Debug or Release
!ENDIF

OUT=build\$(CFG)
CXX=cl.exe
CFLAGS=/nologo /W4 /EHsc /DUNICODE /D_UNICODE /DWINVER=0x0501 /D_WIN32_WINNT=0x0501 /D_WIN32_IE=0x0600 $(OPT)
LIBS=kernel32.lib user32.lib gdi32.lib comctl32.lib comdlg32.lib shell32.lib ole32.lib gdiplus.lib
TARGET=$(OUT)\GaspardRessource.exe

all: $(TARGET)

$(OUT):
	if not exist "$(OUT)" mkdir "$(OUT)"

$(OUT)\main.obj: src\main.cpp src\resources.h $(OUT)
	$(CXX) $(CFLAGS) /c src\main.cpp /Fo"$@" /Fd"$(OUT)\compiler.pdb"

$(OUT)\resources.obj: src\resources.cpp src\resources.h $(OUT)
	$(CXX) $(CFLAGS) /c src\resources.cpp /Fo"$@" /Fd"$(OUT)\compiler.pdb"

$(OUT)\app.res: src\app.rc $(OUT)
	rc.exe /nologo /fo "$@" src\app.rc

$(TARGET): $(OUT)\main.obj $(OUT)\resources.obj $(OUT)\app.res
	link.exe /nologo /MACHINE:X86 /SUBSYSTEM:WINDOWS,5.01 $(LINKOPT) /OUT:"$@" /PDB:"$(OUT)\GaspardRessource.pdb" $(OUT)\main.obj $(OUT)\resources.obj $(OUT)\app.res $(LIBS)

$(OUT)\parser_tests.obj: tests\parser_tests.cpp src\resources.h $(OUT)
	cl.exe /nologo /W4 /EHsc /MT /I src /c tests\parser_tests.cpp /Fo"$@"

$(OUT)\test_resources.obj: src\resources.cpp src\resources.h $(OUT)
	cl.exe /nologo /W4 /EHsc /MT /I src /c src\resources.cpp /Fo"$@"

$(OUT)\parser_tests.exe: $(OUT)\parser_tests.obj $(OUT)\test_resources.obj
	link.exe /nologo /MACHINE:X86 /SUBSYSTEM:CONSOLE,5.01 /OUT:"$@" $(OUT)\parser_tests.obj $(OUT)\test_resources.obj

test: $(OUT)\parser_tests.exe
	$(OUT)\parser_tests.exe

clean:
	if exist "$(OUT)" rmdir /s /q "$(OUT)"
