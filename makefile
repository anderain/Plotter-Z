#====================================================
# * Compiler Related Configuration
#----------------------------------------------------
# - CC			Compiler
# - C_FLAGS		Compilation flags
# - LDFLAGS		Linker flags
#====================================================
CC		  		= gcc
LD				= gcc
C_FLAGS	 		= -c -ansi -Werror -pedantic 
#----------------------------------------------------
DEPS_PATH		= deps
#----------------------------------------------------
COMMON_SRC_PATH = common
COMMON_OBJS		= vlist.o utils.o constants.o
#----------------------------------------------------
FZ_SRC_PATH		= formula-z
FZ_OBJS	 		= lexer.o parser.o
FZ_TEST_EXE 	= fz-test.exe
#----------------------------------------------------
EZ_SRC_PATH		= evaluator-z
EZ_OBJS			= emitter.o eval.o interval.o
EZ_TEST_EXE		= ez-test.exe
EZ_IA_TEST_EXE	= ez-ia-test.exe
#----------------------------------------------------
RZ_SRC_PATH		= renderer-z
RZ_OBJS			= transform.o render.o
RZ_TEST_EXE		= rz-test.exe
#----------------------------------------------------
IZ_SRC_PATH		= interpreter-z
IZ_OBJS			= iz-parser.o iz-compiler.o iz-binary.o iz-canvas.o iz-vm.o
IZ_TEST_EXE		= iz-test.exe
#----------------------------------------------------
SDL_PATH		= plotter-z/sdl/sdl
PZ_LD_FLAGS		= -L$(SDL_PATH)/lib -lmingw32 -lSDLmain -lSDL
PZ_SDL_OBJS		= pz-sdl.o
PZ_SDL_SRC_PATH	= plotter-z/sdl
PZ_SDL_EXE		= pz-sdl.exe
INSPECTOR_OBJ	= inspector-sdl.o
INSPECTOR_EXE	= inspector-sdl.exe

#====================================================
# * Target: SDL version
#====================================================

pz-sdl: $(RZ_OBJS) $(EZ_OBJS) $(FZ_OBJS) $(COMMON_OBJS) $(PZ_SDL_OBJS)
	$(LD) $(RZ_OBJS) $(EZ_OBJS) $(FZ_OBJS) $(COMMON_OBJS) $(PZ_SDL_OBJS)  $(PZ_LD_FLAGS) -o $(PZ_SDL_EXE)

pz-sdl.o: $(PZ_SDL_SRC_PATH)/pz-sdl.c
	$(CC) -I$(SDL_PATH)/include $(C_FLAGS) $(PZ_SDL_SRC_PATH)/pz-sdl.c -o pz-sdl.o

pz-sdl-fixed: $(RZ_OBJS) $(EZ_OBJS) $(FZ_OBJS) $(COMMON_OBJS) pz-sdl-fixed.o
	$(LD) $(RZ_OBJS) $(EZ_OBJS) $(FZ_OBJS) $(COMMON_OBJS) pz-sdl-fixed.o  $(PZ_LD_FLAGS) -o pz-sdl-fixed.exe

pz-sdl-fixed.o: $(PZ_SDL_SRC_PATH)/pz-sdl.c
	$(CC) -DUSE_FIXED_POINT -I$(SDL_PATH)/include $(C_FLAGS) $(PZ_SDL_SRC_PATH)/pz-sdl.c -o pz-sdl-fixed.o

inspector-sdl: $(RZ_OBJS) $(EZ_OBJS) $(FZ_OBJS) $(COMMON_OBJS) $(INSPECTOR_OBJ)
	$(LD) $(RZ_OBJS) $(EZ_OBJS) $(FZ_OBJS) $(COMMON_OBJS) $(INSPECTOR_OBJ)  $(PZ_LD_FLAGS) -o $(INSPECTOR_EXE)

inspector-sdl.o: $(PZ_SDL_SRC_PATH)/inspector-sdl.c
	$(CC) -I$(SDL_PATH)/include $(C_FLAGS) $(PZ_SDL_SRC_PATH)/inspector-sdl.c -o inspector-sdl.o

#====================================================
# * Target: Test Programs
#====================================================

fz-test: $(FZ_OBJS) $(COMMON_OBJS) fz-test-main.o
	$(LD) $(FZ_OBJS) $(COMMON_OBJS) fz-test-main.o -o $(FZ_TEST_EXE)

ez-test: $(EZ_OBJS) $(FZ_OBJS) $(COMMON_OBJS) ez-test-main.o
	$(LD) $(EZ_OBJS) $(FZ_OBJS) $(COMMON_OBJS) ez-test-main.o -o $(EZ_TEST_EXE)

ez-ia-test: $(EZ_OBJS) $(FZ_OBJS) $(COMMON_OBJS) ez-ia-test-main.o
	$(LD) $(EZ_OBJS) $(FZ_OBJS) $(COMMON_OBJS) ez-ia-test-main.o -o $(EZ_IA_TEST_EXE)

rz-test: $(RZ_OBJS) $(FZ_OBJS) $(COMMON_OBJS) rz-test-main.o
	$(LD) $(RZ_OBJS) $(FZ_OBJS) $(COMMON_OBJS) rz-test-main.o -o $(RZ_TEST_EXE)

iz-test: $(IZ_OBJS) $(EZ_OBJS) $(FZ_OBJS) $(COMMON_OBJS) iz-test-main.o
	$(LD) $(IZ_OBJS) $(EZ_OBJS) $(FZ_OBJS) $(COMMON_OBJS) iz-test-main.o -o $(IZ_TEST_EXE)

#====================================================
# * Target: Common Files
#====================================================
vlist.o: $(COMMON_SRC_PATH)/vlist.c $(COMMON_SRC_PATH)/vlist.h
	$(CC) $(C_FLAGS) $(COMMON_SRC_PATH)/vlist.c -o vlist.o

utils.o: $(COMMON_SRC_PATH)/utils.c $(COMMON_SRC_PATH)/utils.h
	$(CC) $(C_FLAGS) $(COMMON_SRC_PATH)/utils.c -o utils.o

constants.o: $(COMMON_SRC_PATH)/constants.c $(COMMON_SRC_PATH)/constants.h
	$(CC) $(C_FLAGS) $(COMMON_SRC_PATH)/constants.c -o constants.o

#====================================================
# * Target: Formula-Z Files
#====================================================
lexer.o: $(FZ_SRC_PATH)/lexer.c $(FZ_SRC_PATH)/fz.h
	$(CC) $(C_FLAGS)  $(FZ_SRC_PATH)/lexer.c -o lexer.o

parser.o: $(FZ_SRC_PATH)/parser.c $(FZ_SRC_PATH)/fz.h
	$(CC) $(C_FLAGS) $(FZ_SRC_PATH)/parser.c -o parser.o

fz-test-main.o: $(FZ_SRC_PATH)/fz-test-main.c $(FZ_SRC_PATH)/fz.h
	$(CC) $(C_FLAGS) -DIS_TEST_PROGRAM $(FZ_SRC_PATH)/fz-test-main.c -o fz-test-main.o

#====================================================
# * Target: Evaluator-Z Files
#====================================================
emitter.o: $(EZ_SRC_PATH)/emitter.c $(EZ_SRC_PATH)/ez.h
	$(CC) $(C_FLAGS)  $(EZ_SRC_PATH)/emitter.c -o emitter.o

eval.o: $(EZ_SRC_PATH)/eval.c $(EZ_SRC_PATH)/ez.h
	$(CC) $(C_FLAGS) $(EZ_SRC_PATH)/eval.c -o eval.o

interval.o: $(EZ_SRC_PATH)/interval.c $(EZ_SRC_PATH)/ez.h
	$(CC) $(C_FLAGS) $(EZ_SRC_PATH)/interval.c -o interval.o

ez-test-main.o: $(EZ_SRC_PATH)/ez-test-main.c $(EZ_SRC_PATH)/ez.h
	$(CC) $(C_FLAGS) -DIS_TEST_PROGRAM $(EZ_SRC_PATH)/ez-test-main.c -o ez-test-main.o

ez-ia-test-main.o: $(EZ_SRC_PATH)/ez-ia-test-main.c $(EZ_SRC_PATH)/ez.h
	$(CC) $(C_FLAGS) -DIS_TEST_PROGRAM $(EZ_SRC_PATH)/ez-ia-test-main.c -o ez-ia-test-main.o

#====================================================
# * Target: Renderer-Z Files
#====================================================
transform.o: $(RZ_SRC_PATH)/transform.c $(RZ_SRC_PATH)/rz.h
	$(CC) $(C_FLAGS)  $(RZ_SRC_PATH)/transform.c -o transform.o

render.o: $(RZ_SRC_PATH)/render.c $(RZ_SRC_PATH)/rz.h
	$(CC) $(C_FLAGS)  $(RZ_SRC_PATH)/render.c -o render.o

rz-test-main.o: $(RZ_SRC_PATH)/rz-test-main.c $(RZ_SRC_PATH)/rz.h
	$(CC) $(C_FLAGS) -DIS_TEST_PROGRAM $(RZ_SRC_PATH)/rz-test-main.c -o rz-test-main.o

#====================================================
# * Interpreter-Z Files
#====================================================
iz-parser.o: $(IZ_SRC_PATH)/iz-parser.c $(IZ_SRC_PATH)/iz-parser.h $(IZ_SRC_PATH)/iz.h
	$(CC) $(C_FLAGS) $(IZ_SRC_PATH)/iz-parser.c -o iz-parser.o

iz-compiler.o: $(IZ_SRC_PATH)/iz-compiler.c $(IZ_SRC_PATH)/iz-parser.h $(IZ_SRC_PATH)/iz.h
	$(CC) $(C_FLAGS) $(IZ_SRC_PATH)/iz-compiler.c -o iz-compiler.o

iz-binary.o: $(IZ_SRC_PATH)/iz-binary.c $(IZ_SRC_PATH)/iz.h
	$(CC) $(C_FLAGS) $(IZ_SRC_PATH)/iz-binary.c -o iz-binary.o

iz-canvas.o: $(IZ_SRC_PATH)/iz-canvas.c $(IZ_SRC_PATH)/iz.h
	$(CC) $(C_FLAGS) $(IZ_SRC_PATH)/iz-canvas.c -o iz-canvas.o

iz-vm.o: $(IZ_SRC_PATH)/iz-vm.c $(IZ_SRC_PATH)/iz.h
	$(CC) $(C_FLAGS) $(IZ_SRC_PATH)/iz-vm.c -o iz-vm.o

iz-test-main.o: $(IZ_SRC_PATH)/iz-test-main.c $(IZ_SRC_PATH)/iz.h
	$(CC) $(C_FLAGS) -DIS_TEST_PROGRAM $(IZ_SRC_PATH)/iz-test-main.c -o iz-test-main.o

#====================================================
# * Clean
#====================================================
.PHONY: clean
clean:
	rm *.o $(FZ_TEST_EXE) $(EZ_TEST_EXE) $(RZ_TEST_EXE) $(IZ_TEST_EXE) $(PZ_SDL_EXE) $(INSPECTOR_EXE)