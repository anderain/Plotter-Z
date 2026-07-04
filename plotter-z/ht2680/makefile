# === tools ===
CC = wcl
CFLAGS = -bt=dos -ms -c

LINK = wcl

FZ_PATH			= ..\..\formula-z
EZ_PATH			= ..\..\evaluator-z
RZ_PATH			= ..\..\renderer-z
COMMON_PATH		= ..\..\common
FRONTEND_OBJS   = pz-ht.obj htlcd.obj
COMMON_OBJS     = constants.obj utils.obj vlist.obj
FZ_OBJS         = lexer.obj parser.obj
EZ_OBJS         = emitter.obj eval.obj
RZ_OBJS         = render.obj transform.obj

OBJS = $(FRONTEND_OBJS) $(COMMON_OBJS) $(FZ_OBJS) $(EZ_OBJS) $(RZ_OBJS)

# === default target ===
all : plotterz.exe

# === link step ===
plotterz.exe : $(OBJS)
    $(LINK) -bt=dos $(OBJS) -fe=plotterz.exe

# === compile rules: frontend ===
pz-ht.obj : pz-ht.c
    $(CC) $(CFLAGS) pz-ht.c

htlcd.obj : htlcd.c
    $(CC) $(CFLAGS) htlcd.c

# === compile rules: common ===
constants.obj : $(COMMON_PATH)\constants.c
    $(CC) $(CFLAGS) $(COMMON_PATH)\constants.c

utils.obj : $(COMMON_PATH)\utils.c
    $(CC) $(CFLAGS) $(COMMON_PATH)\utils.c

vlist.obj : $(COMMON_PATH)\vlist.c
    $(CC) $(CFLAGS) $(COMMON_PATH)\vlist.c

# === compile rules: fz ===
lexer.obj : $(FZ_PATH)\lexer.c
    $(CC) $(CFLAGS) $(FZ_PATH)\lexer.c

parser.obj : $(FZ_PATH)\parser.c
    $(CC) $(CFLAGS) $(FZ_PATH)\parser.c

# === compile rules: ez ===
emitter.obj : $(EZ_PATH)\emitter.c
    $(CC) $(CFLAGS) $(EZ_PATH)\emitter.c

eval.obj : $(EZ_PATH)\eval.c
    $(CC) $(CFLAGS) $(EZ_PATH)\eval.c

# === compile rules: rz ===
render.obj : $(RZ_PATH)\render.c
    $(CC) $(CFLAGS) $(RZ_PATH)\render.c

transform.obj : $(RZ_PATH)\transform.c
    $(CC) $(CFLAGS) $(RZ_PATH)\transform.c

clean :
    del *.obj
    del *.err
    del plotterz.exe